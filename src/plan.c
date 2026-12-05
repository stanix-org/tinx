#include <libutils/string.h>
#include <tinx.h>
#include <stdarg.h>
#include <limits.h>
#include <assert.h>

// TODO : circular dependency detection

static void command_init(command_t *command) {
	string_vector_init(&command->args);
	string_vector_init(&command->env);
	command->cwd = NULL;
}

static void command_destroy(command_t *command) {
	utils_vector_destroy(&command->args);
	utils_vector_destroy(&command->env);
}

plan_t *plan_create(config_t *config) {
	plan_t *plan = xzalloc(sizeof(plan_t));
	utils_vector_init(&plan->actions, sizeof(plan_action_t));
	plan->config = config;
	return plan;
}

static void add_variable(utils_vector_t *vector, const char *name, const char *value) {
	if (!value) return;
	plan_var_t plan_var = {
		.name = (char*)name,
		.value = (char*)value,
	};
	utils_vector_push_back(vector, &plan_var);
}

static const char *plan_get_value(plan_t *plan, utils_vector_t *variables, const char *name) {
	if (variables) {
		utils_vector_typed_foreach (plan_var_t, variable, variables) {
			if (!strcmp(variable->name, name)) {
				return variable->value;
			}
		}
	}

	option_t *option = config_get_option(plan->config, name);
	if (option) return option->name;

	option_def_t *option_def = site_get_option_def(plan->config->site, name);
	if (option_def) return option_def->default_value;

	if (!strcmp(name, "top")) return plan->config->site_dir;

	return NULL;
}

static char *plan_expand_string(plan_t *plan, utils_vector_t *variables, const char *value) {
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
				const char *var_value = plan_get_value(plan, variables, var_name);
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

plan_action_t *plan_add_action(plan_t *plan, int action, const char *subject) {
	plan_action_t plan_action = {
		.action         = action,
		.subject        = xstrdup(subject),
	};
	utils_vector_init(&plan_action.commands, sizeof(plan_command_t));

	return utils_vector_push_back(&plan->actions, &plan_action);
}

int plan_action_add_command(plan_t *plan, plan_action_t *plan_action, utils_vector_t *variables, command_t *command) {
	plan_command_t plan_command = {
		.cwd = NULL,
	};
	string_vector_init(&plan_command.args);
	utils_vector_init(&plan_command.env, sizeof(plan_var_t));

	utils_vector_typed_foreach (char *, str, &command->args) {
		char *value = plan_expand_string(plan, variables, *str);
		if (!value) {
			// TODO : avoid leak
			return -1;
		}
		string_vector_push_back(&plan_command.args, value);
	}

	// TODO : parse env
	
	if (command->cwd) plan_command.cwd = xstrdup(command->cwd);

	if (!utils_vector_push_back(&plan_action->commands, &plan_command)) {
		plan_command_destroy(&plan_command);
		return -1;
	}
	return 0;
}

int plan_add_commands(plan_t *plan, int action, const char *subject, utils_vector_t *variables, utils_vector_t *commands) {
	if (commands->count < 1) return 0;
	plan_action_t *plan_action = plan_add_action(plan, action, subject);
	if (!plan_action) return -1;
	utils_vector_typed_foreach (command_t, command, commands) {
		if (plan_action_add_command(plan, plan_action, variables, command) < 0) return -1;
	}
	return 0;
}

int plan_add_simple_command(plan_t *plan, int action, const char *subject, utils_vector_t *variables, const char *arg, ...) {
	command_t command;
	command_init(&command);
	
	va_list args;
	va_start(args, arg);
	while (arg) {
		string_vector_push_back(&command.args, (char*)arg);
		arg = va_arg(args, const char *);
	}
	va_end(args);

	plan_action_t *plan_action = plan_add_action(plan, action, subject);
	if (!plan_action) {
error:
		command_destroy(&command);
		return -1;
	}

	if (plan_action_add_command(plan, plan_action, variables, &command) < 0) goto error;
	command_destroy(&command);
	return 0;
}

int plan_add_simple_commands(plan_t *plan, int action, const char *subject, utils_vector_t *variables, const char *arg, ...) {
	plan_action_t *plan_action = plan_add_action(plan, action, subject);
	if (!plan_action) return -1;

	command_t current_command;
	command_init(&current_command);

	va_list args;
	va_start(args, arg);

	int ret = 0;
	for (;;) {
		if (!arg) {
			// a NULL mark the end of a command
			if (plan_action_add_command(plan, plan_action, variables, &current_command) < 0) {
				ret = -1;
				break;
			}

			arg = va_arg(args, const char *);
			if (!arg) {
				// two NULL mark the final end
				break;
			}
			utils_vector_clear(&current_command.args);
		} else {
			string_vector_push_back(&current_command.args, (char*)arg);
			arg = va_arg(args, const char *);
		}
	}
	va_end(args);

	command_destroy(&current_command);
	return ret;
}

static int plan_install_source_build_dependencies(plan_t *plan, source_t *source) {
	utils_vector_typed_foreach (package_t *, build_dependency, &source->build_dependencies) {
		if (plan_add_package(plan, *build_dependency, ACTION_INSTALL) < 0) return -1;
	}
	return 0;
}

static int plan_fetch_source(plan_t *plan, source_t *source, utils_vector_t *variables) {
	switch (source->type) {
	case SOURCE_GIT:;
		char ref[256];
		if (source->tag) {
			snprintf(ref, sizeof(ref), "refs/tags/%s:refs/tags/%s", source->tag, source->tag);
		} else {
			assert(source->commit);
			snprintf(ref, sizeof(ref), "refs/tags/%s", source->commit);
		}
		return plan_add_simple_commands(plan, ACTION_FETCH, source->name, variables,
			"git", "-C", "${source_dir}", "init", NULL,
			"git", "-C", "${source_dir}", "remote", "add", "origin", source->git, NULL,
			"git", "-C", "${source_dir}", "fetch", "--depth=1", "origin", ref, NULL,
			NULL);
	case SOURCE_TAR:;
		char tar_path[PATH_MAX];
		snprintf(tar_path, sizeof(tar_path), "%s/%s", plan->config->source_dir, get_basename(source->tar));
		return plan_add_simple_command(plan, ACTION_FETCH, source->name, variables, "curl", "-L", "-o", tar_path, source->tar, NULL);
		// TODO : check sum
	}
	return 0;
}

static int plan_checkout_source(plan_t *plan, source_t *source, utils_vector_t *variables) {
	if (plan_fetch_source(plan, source, variables) < 0) return -1;

	switch (source->type) {
	case SOURCE_GIT:
		plan_add_simple_command(plan, ACTION_CHECKOUT, source->name, variables, "git", "-C", "${source_dir}", "checkout", "--detach", source->tag ? source->tag : source->commit, NULL);
		break;
	}
	return 0;
}

static int plan_patch_source(plan_t *plan, source_t *source, utils_vector_t *variables) {
	if (plan_checkout_source(plan, source, variables) < 0) return -1;
		// TODO : apply patches
		// patch -d "$SOURCE_DIR" -ruN -f -p1 -i "$PATCH"
	return 0;
}

static int plan_prepare_source(plan_t *plan, source_t *source, utils_vector_t *variables) {
	plan_install_source_build_dependencies(plan, source);

	if (plan_patch_source(plan, source, variables) < 0) return -1;
	return plan_add_commands(plan, ACTION_PREPARE, source->name, variables, &source->prepare);
}

int plan_add_source(plan_t *plan, source_t *source, int action) {
	utils_vector_t variables;
	utils_vector_init(&variables, sizeof(plan_var_t));

	char source_buf[PATH_MAX];
	add_variable(&variables, "source_dir", config_get_source_dir(plan->config, source, source_buf, sizeof(source_buf)));
	add_variable(&variables, "version", source->version);
	add_variable(&variables, "revision", source->revision);

	int ret = 0;
	switch (action) {
	case ACTION_FETCH:
		ret = plan_fetch_source(plan, source, &variables);
		break;
	case ACTION_CHECKOUT:
		ret = plan_checkout_source(plan, source, &variables);
		break;
	case ACTION_PATCH:
		ret = plan_patch_source(plan, source, &variables);
		break;
	case ACTION_PREPARE:
		ret = plan_prepare_source(plan, source, &variables);
		break;
	}
	utils_vector_destroy(&variables);
	return ret;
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

static int plan_configure_package(plan_t *plan, package_t *package, utils_vector_t *variables) {
	if (plan_install_package_build_dependencies(plan, package) < 0) return -1;
	if (plan_install_package_dependencies(plan, package) < 0) return -1;
	if (package->source && plan_add_source(plan, package->source, ACTION_PREPARE) < 0) return -1;
	return plan_add_commands(plan, ACTION_CONFIGURE, package->name, variables, &package->configure);
}

static int plan_build_package(plan_t *plan, package_t *package, utils_vector_t *variables) {
	if (plan_configure_package(plan, package, variables) < 0) return -1;

	return plan_add_commands(plan, ACTION_BUILD, package->name, variables, &package->build);
}

static int plan_install_package(plan_t *plan, package_t *package, utils_vector_t *variables) {
	// TODO : install
	return plan_build_package(plan, package, variables);
}

int plan_add_package(plan_t *plan, package_t *package, int action) {
	utils_vector_t variables;
	utils_vector_init(&variables, sizeof(plan_var_t));

	char source_buf[PATH_MAX];
	if (package->source) add_variable(&variables, "source_dir", config_get_source_dir(plan->config, package->source, source_buf, sizeof(source_buf)));
	char build_buf[PATH_MAX];
	add_variable(&variables, "build_dir", config_get_package_build_dir(plan->config, package, build_buf, sizeof(build_buf)));
	add_variable(&variables, "version", package->version);
	add_variable(&variables, "revision", package->revision);
	char parallelism[64];
	snprintf(parallelism, sizeof(parallelism), "%ld", plan->config->parallelism ? plan->config->parallelism : os_get_nproc());
	add_variable(&variables, "parallelism", parallelism);

	int ret = 0;
	switch (action) {
	case ACTION_CONFIGURE:
		ret = plan_configure_package(plan, package, &variables);
		break;
	case ACTION_BUILD:
		ret = plan_build_package(plan, package, &variables);
		break;
	case ACTION_INSTALL:
		ret = plan_install_package(plan, package, &variables);
		break;
	}
	utils_vector_destroy(&variables);
	return ret;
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
	case ACTION_CONFIGURE:
		return "configure";
	case ACTION_BUILD:
		return "build";
	case ACTION_INSTALL:
		return "install";
	default:
		return "unknown";
	}
}

static void plan_action_print(plan_action_t *plan_action) {
	fprintf(stderr, "%-9s %s\n", action_to_string(plan_action->action), plan_action->subject);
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

	utils_vector_typed_foreach (plan_command_t, plan_command, &plan_action->commands) {
		if (plan_command_execute(plan_command) < 0) return -1;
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
	utils_vector_typed_foreach (plan_command_t, plan_command, &plan_action->commands) {
		plan_command_destroy(plan_command);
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
