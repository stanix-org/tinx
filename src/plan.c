#include <libutils/string.h>
#include <tinx.h>
#include <stdarg.h>
#include <limits.h>
#include <assert.h>

// TODO : circular dependency detection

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

int plan_add_action(plan_t *plan, int action, const char *subject, void *data) {
	plan_action_t plan_action = {
		.action         = action,
		.subject        = xstrdup(subject),
		.data           = data,
	};

	return utils_vector_push_back(&plan->actions, &plan_action) == NULL ? -1 : 0;
}

static int plan_install_source_build_dependencies(plan_t *plan, source_t *source) {
	utils_vector_typed_foreach (package_t *, build_dependency, &source->build_dependencies) {
		if (plan_add_package(plan, *build_dependency, ACTION_INSTALL) < 0) return -1;
	}
	return 0;
}

static int plan_add_fetch_source(plan_t *plan, source_t *source) {
	// local sources won't need fetch
	if (source->type == SOURCE_DIR) return 0;
	return plan_add_action(plan, ACTION_FETCH, source->name, source);
}

static int plan_add_checkout_source(plan_t *plan, source_t *source) {
	// local sources won't need checkout
	if (source->type == SOURCE_DIR) return 0;
	if (plan_add_fetch_source(plan, source) < 0) return -1;
	return plan_add_action(plan, ACTION_CHECKOUT, source->name, source);
}

static int plan_add_patch_source(plan_t *plan, source_t *source) {
	if (plan_add_checkout_source(plan, source) < 0) return -1;
	if (source->patches.count == 0) return 0;
	return plan_add_action(plan, ACTION_PATCH, source->name, source);
}

static int plan_add_prepare_source(plan_t *plan, source_t *source) {
	if (plan_add_patch_source(plan, source) < 0) return -1;
	if (plan_install_source_build_dependencies(plan, source) < 0) return -1;
	if (source->prepare.count == 0) return 0;
	return plan_add_action(plan, ACTION_PREPARE, source->name, source);
}

int plan_add_source(plan_t *plan, source_t *source, int action) {
	switch (action) {
	case ACTION_FETCH:
		return plan_add_fetch_source(plan, source);
	case ACTION_CHECKOUT:
		return plan_add_checkout_source(plan, source);
	case ACTION_PATCH:
		return plan_add_patch_source(plan, source);
	case ACTION_PREPARE:
		return plan_add_prepare_source(plan, source);
	default:
		return 0;
	}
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

static int plan_add_configure_package(plan_t *plan, package_t *package) {
	if (plan_install_package_build_dependencies(plan, package) < 0) return -1;
	if (plan_install_package_dependencies(plan, package) < 0) return -1;
	if (package->source && plan_add_prepare_source(plan, package->source) < 0) return -1;
	if (package->configure.count == 0) return 0;
	return plan_add_action(plan, ACTION_CONFIGURE, package->name, package);
}

static int plan_add_build_package(plan_t *plan, package_t *package) {
	if (plan_add_configure_package(plan, package) < 0) return -1;
	if (package->build.count == 0) return 0;
	return plan_add_action(plan, ACTION_BUILD, package->name, package);
}

static int plan_add_install_package(plan_t *plan, package_t *package) {
	if (plan_add_build_package(plan, package) < 0) return -1;
	if (package->install.count == 0) return 0;
	return plan_add_action(plan, ACTION_INSTALL, package->name, package);
}

int plan_add_package(plan_t *plan, package_t *package, int action) {
	switch (action) {
	case ACTION_CONFIGURE:
		return plan_add_configure_package(plan, package);
	case ACTION_BUILD:
		return plan_add_build_package(plan, package);
	case ACTION_INSTALL:
		return plan_add_install_package(plan, package);
	default:
		return 0;
	}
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

static bool simple_exec(const char *cwd, const char *arg, ...) {
	utils_vector_t command_args;
	string_vector_init(&command_args);

	va_list args;
	va_start(args, arg);
	while (arg) {
		string_vector_push_back(&command_args, (char*)arg);
		arg = va_arg(args, const char *);
	}

	bool ret = os_exec(&command_args, NULL, cwd);
	utils_vector_destroy(&command_args);
	return ret;
}

static bool plan_exec_command(plan_t *plan, const char *default_cwd, command_t *command) {
	(void)plan;
	utils_vector_t args;
	string_vector_init(&args);
	utils_vector_typed_foreach (const char *, arg, &command->args) {
		char *value = plan_expand_string(plan, NULL, *arg);
		if (!value) {
error:
			string_vector_destroy(&args);
			return false;
		}
		if (!string_vector_push_back(&args, value)) goto error;
	}
	
	char *cwd = NULL;
	if (command->cwd) {
		cwd = plan_expand_string(plan, NULL, command->cwd);
		if (!cwd) goto error;
	}

	bool ret = os_exec(&args, &command->env, cwd ? cwd : default_cwd);
	string_vector_destroy(&args);
	free(cwd);
	return ret;
}

static bool plan_exec_commands(plan_t *plan, const char *default_cwd, utils_vector_t *commands) {
	utils_vector_typed_foreach (command_t, command, commands) {
		if (!plan_exec_command(plan, default_cwd, command)) return false;
	}
	return true;
}

static bool plan_fetch_source(plan_t *plan, source_t *source) {
	char source_buf[PATH_MAX];
	const char *source_dir = config_get_source_dir(plan->config, source, source_buf, sizeof(source_buf));
	switch (source->type) {
	case SOURCE_GIT:
		if (!os_mkdir_parents(source_dir)) return false;
		// we use -b to avoid the warning
		if (!simple_exec(source_dir, "git", "init", "-b", "master", NULL)) return false;
		if (!simple_exec(source_dir, "git", "remote", "add", "origin", source->git, NULL) && !simple_exec(source_dir, "git", "remote", "set-url", "origin", source->git, NULL)) return false;
		char ref[256];
		if (source->tag) {
			snprintf(ref, sizeof(ref), "refs/tags/%s:refs/tags/%s", source->tag, source->tag);
		} else {
			assert(source->commit);
			snprintf(ref, sizeof(ref), "%s", source->commit);
		}
		if (!simple_exec(source_dir, "git", "fetch", "--depth=1", "origin", ref, NULL)) return false;
		break;
	case SOURCE_TAR:;
		if (!os_mkdir_parents(source_dir)) return false;
		if (!simple_exec(plan->config->source_dir, "curl", "-L",  "-o", get_basename(source->tar), source->tar, NULL)) return false;
		break;
	}

	char fetched_path[PATH_MAX];
	snprintf(fetched_path, sizeof(fetched_path), "%s/.tinx-fetched", source_dir);
	return os_touch(fetched_path);
}

static bool plan_checkout_source(plan_t *plan, source_t *source) {
	char source_buf[PATH_MAX];
	const char *source_dir = config_get_source_dir(plan->config, source, source_buf, sizeof(source_buf));
	switch (source->type) {
	case SOURCE_GIT:
		if (!simple_exec(source_dir, "git", "checkout", "--detach", source->tag ? source->tag : source->commit, NULL)) return false;
		break;
	case SOURCE_TAR:
		fprintf(stderr, "TODO : tar checkout\n");
		break;
	}

	char checked_path[PATH_MAX];
	snprintf(checked_path, sizeof(checked_path), "%s/.tinx-checked", source_dir);
	return os_touch(checked_path);
}

static bool plan_prepare_source(plan_t *plan, source_t *source) {
	char source_buf[PATH_MAX];
	const char *source_dir = config_get_source_dir(plan->config, source, source_buf, sizeof(source_buf));

	if (!plan_exec_commands(plan, source_dir, &source->prepare)) return false;

	char prepared_path[PATH_MAX];
	snprintf(prepared_path, sizeof(prepared_path), "%s/.tinx-prepared", source_dir);
	return os_touch(prepared_path);
}

static bool plan_action_execute(plan_t *plan, plan_action_t *plan_action, size_t index, size_t total) {
	fprintf(stderr, "[%zu/%zu] %s %s\n", index + 1, total, action_to_string(plan_action->action), plan_action->subject);

	switch (plan_action->action) {
	case ACTION_FETCH:
		return plan_fetch_source(plan, plan_action->data);
	case ACTION_CHECKOUT:
		return plan_checkout_source(plan, plan_action->data);
	case ACTION_PREPARE:
		return plan_prepare_source(plan, plan_action->data);
	default:
		fprintf(stderr, "TODO : %s\n", action_to_string(plan_action->action));
		return true;
	}
}

int plan_execute(plan_t *plan) {
	utils_vector_typed_indexed_foreach (plan_action_t, plan_action, i, &plan->actions) {
		if (!plan_action_execute(plan, plan_action, i, plan->actions.count)) return -1;
	}
	return 0;
}

static void plan_action_destroy(plan_action_t *plan_action) {
	free(plan_action->subject);
}

void plan_free(plan_t *plan) {
	utils_vector_typed_foreach (plan_action_t, plan_action, &plan->actions) {
		plan_action_destroy(plan_action);
	}
	utils_vector_destroy(&plan->actions);
	free(plan);
}
