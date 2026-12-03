#include <libutils/string.h>
#include <tinx.h>
#include <limits.h>
#include <assert.h>

// TODO : circular dependency detection

plan_t *plan_create(config_t *config) {
	plan_t *plan = xzalloc(sizeof(plan_t));
	utils_vector_init(&plan->actions, sizeof(plan_action_t));
	plan->config = config;
	return plan;
}

typedef struct variable {
	const char *name;
	const char *value;
} variable_t;

static const char *plan_get_value(plan_t *plan, variable_t *variables, size_t variables_count, const char *name) {
	for (size_t i = 0; i < variables_count; i++) {
		if (!strcmp(variables[i].name, name)) {
			return variables[i].value;
		}
	}

	option_t *option = config_get_option(plan->config, name);
	if (option) return option->name;

	option_def_t *option_def = site_get_option_def(plan->config->site, name);
	if (option_def) return option_def->default_value;

	// TODO : remove this
	if (!strcmp(name, "source_dir")) return "/path/to/source/dir";


	return NULL;
}

static char *plan_expand_string(plan_t *plan, variable_t *variables, size_t variables_count, const char *value) {
	utils_string_t str;
	utils_string_init(&str);
	const char *src = value;
	while (*src) {
		if (*src == '$') {
			src++;
			switch (*src) {
			case '{':
				src++;
				const char *start = src;
				while (*src && *src != '}') {
					src++;
				}
				if (*src != '}') {
					error("invalid string '%s' : unterminated variable expansion", value);
					goto error;
				}
				char *var_name = xstrndup(start, src - start);
				const char *var_value = plan_get_value(plan, variables, variables_count, var_name);
				if (!var_value) {
					error("invalid string '%s' : unknown variable '%s'", value, var_name);
					free(var_name);
					goto error;
				}
				free(var_name);
				utils_string_append_cstr(&str, var_value);
				break;
			case '$':
				utils_string_append_char(&str, '$');
				break;
			default:
				error("invalid string '%s' : must have a '$' or '{' after a '$'", value);
error:
				utils_string_destroy(&str);
				return NULL;
			}
		} else {
			utils_string_append_char(&str, *src);
		}
		src++;
	}
	return (char*)utils_string_to_cstr(&str);
}

static void plan_command_destroy(plan_command_t *plan_command) {
	utils_vector_typed_foreach (plan_var_t, var, &plan_command->env) {
		free(var->name);
		free(var->value);
	}
	utils_vector_destroy(&plan_command->env);
	string_vector_destroy(&plan_command->args);
	free(plan_command->cwd);
}

int plan_add_action(plan_t *plan, int action, const char *subject, utils_vector_t *commands, size_t commands_count) {
	plan_action_t plan_action = {
		.action         = action,
		.subject        = xstrdup(subject),
		.commands_count = commands_count,
		.commands        = xzalloc(sizeof(plan_command_t) * commands_count),
	};

	for (size_t i = 0; i < commands_count; i++) {
		string_vector_init(&plan_action.commands[i].args);
		utils_vector_init(&plan_action.commands[i].env, sizeof(plan_var_t));
		plan_action.commands[i].cwd = NULL;
		utils_vector_typed_foreach (char *, str, &commands[i]) {
			char *value = plan_expand_string(plan, NULL, 0, *str);
			if (!value) {
				for (size_t j = 0; j <= i; j++) {
					plan_command_destroy(&plan_action.commands[i]);
					return -1;
				}
			}
			string_vector_push_back(&plan_action.commands[i].args, value);
		}
	}
	utils_vector_push_back(&plan->actions, &plan_action);
	return 0;
}

int plan_add_command(plan_t *plan, int action, const char *subject, const char *arg, ...) {
	utils_vector_t command;
	string_vector_init(&command);
	va_list args;
	va_start(args, arg);
	while (arg) {
		string_vector_push_back(&command, (char*)arg);
		arg = va_arg(args, const char *);
	}
	va_end(args);

	int ret = plan_add_action(plan, action, subject, &command, 1);
	utils_vector_destroy(&command);
	return ret;
}

int plan_add_commands(plan_t *plan, int action, const char *subject, const char *arg, ...) {
	utils_vector_t commands;
	utils_vector_init(&commands, sizeof(utils_vector_t));
	utils_vector_t current_command;
	string_vector_init(&current_command);

	va_list args;
	va_start(args, arg);

	for (;;) {
		if (!arg) {
			// a NULL mark the end of a command
			utils_vector_push_back(&commands, &current_command);

			arg = va_arg(args, const char *);
			if (!arg) {
				// two NULL mark the final end
				break;
			}
			string_vector_init(&current_command);
		} else {
			string_vector_push_back(&current_command, (char*)arg);
			arg = va_arg(args, const char *);
		}
	}
	va_end(args);

	int ret = plan_add_action(plan, action, subject, commands.data, commands.count);
	utils_vector_typed_foreach (utils_vector_t, command, &commands) {
		utils_vector_destroy(command);
	}
	utils_vector_destroy(&commands);
	return ret;
}

static int plan_install_source_build_dependencies(plan_t *plan, source_t *source) {
	utils_vector_typed_foreach (package_t *, build_dependency, &source->build_dependencies) {
		if (plan_add_package(plan, *build_dependency, ACTION_INSTALL) < 0) return -1;
	}
	return 0;
}

static int plan_fetch_source(plan_t *plan, source_t *source) {
	switch (source->type) {
	case SOURCE_GIT:;
		char ref[256];
		if (source->tag) {
			snprintf(ref, sizeof(ref), "refs/tags/%s:refs/tags/%s", source->tag, source->tag);
		} else {
			assert(source->commit);
			snprintf(ref, sizeof(ref), "refs/tags/%s", source->commit);
		}
		return plan_add_commands(plan, ACTION_FETCH, source->name,
			"git", "-C", "${source_dir}", "init", NULL,
			"git", "-C", "${source_dir}", "remote", "add", "origin", source->git, NULL,
			"git", "-C", "${source_dir}", "fetch", "--depth=1", "origin", ref, NULL,
			NULL);
	case SOURCE_TAR:;
		char tar_path[PATH_MAX];
		snprintf(tar_path, sizeof(tar_path), "%s/%s", plan->config->source_dir, get_basename(source->tar));
		return plan_add_command(plan, ACTION_FETCH, source->name, "curl", "-L", "-o", tar_path, source->tar, NULL);
		// TODO : check sum
	}
	return 0;
}

static int plan_checkout_source(plan_t *plan, source_t *source) {
	if (plan_fetch_source(plan, source) < 0) return -1;

	switch (source->type) {
	case SOURCE_GIT:
		plan_add_command(plan, ACTION_CHECKOUT, source->name, "git", "-C", "${source_dir}", "checkout", "--detach", source->tag ? source->tag : source->commit, NULL);
		break;
	}
	return 0;
}

static int plan_patch_source(plan_t *plan, source_t *source) {
	if (plan_checkout_source(plan, source) < 0) return -1;
		// TODO : apply patches
		// patch -d "$SOURCE_DIR" -ruN -f -p1 -i "$PATCH"
	return 0;
}

static int plan_prepare_source(plan_t *plan, source_t *source) {
	plan_install_source_build_dependencies(plan, source);

	if (plan_patch_source(plan, source) < 0) return -1;
	if (source->prepare.count > 0) plan_add_action(plan, ACTION_PREPARE, source->name, &source->prepare, 1);
	return 0;
}

int plan_add_source(plan_t *plan, source_t *source, int action) {
	switch (action) {
	case ACTION_FETCH:
		return plan_fetch_source(plan, source);
	case ACTION_CHECKOUT:
		return plan_checkout_source(plan, source);
	case ACTION_PATCH:
		return plan_patch_source(plan, source);
	case ACTION_PREPARE:
		return plan_prepare_source(plan, source);
	}
	return 0;
}

static int plan_install_package_build_dependencies(plan_t *plan, package_t *package) {
	utils_vector_typed_foreach (package_t *, build_dependency, &package->build_dependencies) {
		if (plan_add_package(plan, *build_dependency, ACTION_INSTALL) < 0) return -1;
	}
	return 0;
}

static int plan_install_package_dependencies(plan_t *plan, package_t *package) {
	utils_vector_typed_foreach (package_t *, dependency, &package->dependencies) {
		if (plan_add_package(plan, *dependency, ACTION_INSTALL) < 0) return -1;
	}
	return 0;
}

static int plan_configure_package(plan_t *plan, package_t *package) {
	if (plan_install_package_build_dependencies(plan, package) < 0) return -1;
	if (plan_install_package_dependencies(plan, package) < 0) return -1;
	// TODO : use build system
	if (package->configure.count > 0) plan_add_action(plan, ACTION_CONFIGURE, package->name, &package->configure, 1);
	return 0;
}

static int plan_build_package(plan_t *plan, package_t *package) {
	if (plan_configure_package(plan, package) < 0) return -1;
	// TODO : use build system
	if (package->build.count > 0) plan_add_action(plan, ACTION_BUILD, package->name, &package->build, 1);
	return 0;
}

int plan_add_package(plan_t *plan, package_t *package, int action) {
	switch (action) {
	case ACTION_CONFIGURE:
		return plan_configure_package(plan, package);
	case ACTION_BUILD:
		return plan_build_package(plan, package);
	}
	return 0;
}

static const char *action_to_string(int action) {
	switch (action) {
	case ACTION_FETCH:
		return "fetch";
	case ACTION_CHECKOUT:
		return "checkout";
	case ACTION_PATCH:
		return "patch";
	case ACTION_PREPARE:
		return "prepare";
	default:
		return "unknown";
	}
}

static void plan_action_print(plan_action_t *plan_action) {
	fprintf(stderr, "%s %s\n", action_to_string(plan_action->action), plan_action->subject);
}


void plan_print(plan_t *plan) {
	fprintf(stderr, "current plan:\n");
	utils_vector_typed_foreach (plan_action_t, plan_action, &plan->actions) {
		plan_action_print(plan_action);
	}
}

static int plan_command_execute(plan_command_t *plan_command) {
	// TODO : actually execute
	utils_vector_typed_foreach (char *, arg, &plan_command->args) {
		fprintf(stderr, "%s ", *arg);
	}
	fprintf(stderr, "\n");
	return 0;
}

static int plan_action_execute(plan_action_t *plan_action, size_t index, size_t total) {
	fprintf(stderr, "[%zu/%zu] %s %s\n", index + 1, total, action_to_string(plan_action->action), plan_action->subject);
	for (size_t i = 0; i < plan_action->commands_count; i++) {
		if (plan_command_execute(&plan_action->commands[i]) < 0) return -1;
	}
	return 0;
}

int plan_execute(plan_t *plan) {
	utils_vector_typed_indexed_foreach (plan_action_t, plan_action, i, &plan->actions) {
		if (plan_action_execute(plan_action, i, plan->actions.count) < 0) return -1;
	}
	return 0;
}

static void plan_action_destroy(plan_action_t *plan_action) {
	for (size_t i = 0; i < plan_action->commands_count; i++) {
		plan_command_destroy(&plan_action->commands[i]);
	}
	free(plan_action->subject);
}

void plan_free(plan_t *plan) {
	utils_vector_typed_foreach (plan_action_t, plan_action, &plan->actions) {
		plan_action_destroy(plan_action);
	}
	utils_vector_destroy(&plan->actions);
	free(plan);
}
