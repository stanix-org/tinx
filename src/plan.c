#include <libutils/string.h>
#include <tinx.h>
#include <stdarg.h>
#include <limits.h>
#include <assert.h>

// TODO : circular dependency detection

static bool plan_add_install_package(plan_t *plan, package_t *package, int force);
static bool plan_add_pull_package(plan_t *plan, package_t *package, int force);

static bool plan_add_action(plan_t *plan, int action, const char *subject, void *data) {
	plan_action_t plan_action = {
		.action         = action,
		.subject        = xstrdup(subject),
		.data           = data,
	};

	return utils_vector_push_back(&plan->actions, &plan_action) != NULL;
}

static bool plan_has_action(plan_t *plan, int action, void *data) {
	// TODO : use an action or something
	utils_vector_typed_foreach (plan_action_t, plan_action, &plan->actions) {
		if (plan_action->action == action && plan_action->data == data) {
			return true;
		}
	}
	return false;
}

static bool plan_check_stamp(const char *dir, const char *stamp) {
	char buf[PATH_MAX];
	snprintf(buf, sizeof(buf), "%s/%s", dir, stamp);
	return file_exist(buf);
}

static bool plan_check_source_stamp(plan_t *plan, source_t *source, const char *stamp) {
	char buf[PATH_MAX];
	const char *source_dir = config_get_source_dir(plan->config, source, buf, sizeof(buf));
	return plan_check_stamp(source_dir, stamp);
}

static bool plan_check_package_stamp(plan_t *plan, package_t *package, const char *stamp) {
	char buf[PATH_MAX];
	const char *build_dir = config_get_package_build_dir(plan->config, package, buf, sizeof(buf));
	return plan_check_stamp(build_dir, stamp);
}

static bool plan_check_tool_stamp(plan_t *plan, package_t *tool, const char *stamp) {
	char buf[PATH_MAX];
	const char *tool_dir = config_get_package_tool_dir(plan->config, tool, buf, sizeof(buf));
	return plan_check_stamp(tool_dir, stamp);
}

static bool plan_force(int action, int force) {
	return force && action >= force;
}

static bool plan_install_source_build_dependencies(plan_t *plan, source_t *source) {
	utils_vector_typed_foreach (package_t *, build_dependency, &source->build_dependencies) {
		if (!plan_add_install_package(plan, *build_dependency, 0)) return false;
	}
	return true;
}

static bool plan_add_fetch_source(plan_t *plan, source_t *source, int force) {
	if (plan_has_action(plan, ACTION_FETCH, source)) return true;
	// local sources won't need fetch
	if (source->type == SOURCE_DIR) return true;

	if (!plan_force(ACTION_FETCH, force) && plan_check_source_stamp(plan, source, ".tinx-fetched")) return true;

	return plan_add_action(plan, ACTION_FETCH, source->name, source);
}

static bool plan_add_checkout_source(plan_t *plan, source_t *source, int force) {
	if (plan_has_action(plan, ACTION_CHECKOUT, source)) return true;
	// local sources won't need checkout
	if (source->type == SOURCE_DIR) return true;

	if (!plan_force(ACTION_CHECKOUT, force) && plan_check_source_stamp(plan, source, ".tinx-checked")) return true;

	if (!plan_add_fetch_source(plan, source, force)) return false;
	return plan_add_action(plan, ACTION_CHECKOUT, source->name, source);
}

static bool plan_add_patch_source(plan_t *plan, source_t *source, int force) {
	if (plan_has_action(plan, ACTION_PATCH, source)) return true;
	if (!plan_force(ACTION_PATCH, force) && plan_check_source_stamp(plan, source, ".tinx-patched")) return true;
	if (!plan_add_checkout_source(plan, source, force)) return false;
	
	if (source->patches.count == 0) return true;
	return plan_add_action(plan, ACTION_PATCH, source->name, source);
}

static bool plan_add_prepare_source(plan_t *plan, source_t *source, int force) {
	if (plan_has_action(plan, ACTION_PREPARE, source)) return true;
	if (!plan_force(ACTION_PREPARE, force) && plan_check_source_stamp(plan, source, ".tinx-prepared")) return true;
	if (!plan_install_source_build_dependencies(plan, source)) return false;
	if (!plan_add_patch_source(plan, source, force)) return false;
	if (source->prepare.count == 0) return true;
	return plan_add_action(plan, ACTION_PREPARE, source->name, source);
}

static bool plan_install_package_manager(plan_t *plan) {
	utils_vector_typed_foreach (package_t *, dependency, &plan->config->site->package_manager.dependencies) {
		if (!plan_add_install_package(plan, *dependency, 0)) return false;
	}
	return true;
}

static bool plan_install_package_build_dependencies(plan_t *plan, package_t *package) {
	utils_vector_typed_foreach (package_t *, build_dependency, &package->build_dependencies) {
		if (!plan_add_install_package(plan, *build_dependency, 0)) return false;
	}

	// the package manager is a build dependency
	if (package->type == PACKAGE_HOST && !plan_install_package_manager(plan)) return false;
	return true;
}

static bool plan_install_package_dependencies(plan_t *plan, package_t *package) {
	utils_vector_typed_foreach (package_t *, dependency, &package->dependencies) {
		if (!plan_add_install_package(plan, *dependency, 0)) return false;
	}
	return true;
}

static const char *plan_get_package_package_path(plan_t *plan, package_t *package, char *buf, size_t buf_size) {
	switch (package->type) {
	case PACKAGE_HOST:
		// TODO ask the package manager?
		return NULL;
	case PACKAGE_TOOL:
		snprintf(buf, buf_size, "%s/%s-%s_%s-"HOST".tar.gz", plan->config->tool_dir, package->name, package->version ? package->version : "0.0.0", package->revision ? package->revision : "0");
		return buf;
	default:
		return NULL;
	}
}

static bool plan_add_configure_package(plan_t *plan, package_t *package, int force) {
	if (plan_has_action(plan, ACTION_CONFIGURE, package)) return true;
	if (!plan_force(ACTION_CONFIGURE, force) && plan_check_package_stamp(plan, package, ".tinx-configured")) return true;
	if (!plan_install_package_build_dependencies(plan, package)) return false;
	if (!plan_install_package_dependencies(plan, package)) return false;
	if (package->source && !plan_add_prepare_source(plan, package->source, force)) return false;
	if (package->configure.count == 0) return true;
	return plan_add_action(plan, ACTION_CONFIGURE, package->name, package);
}

static bool plan_add_build_package(plan_t *plan, package_t *package, int force) {
	if (plan_has_action(plan, ACTION_BUILD, package)) return true;
	if (!plan_force(ACTION_BUILD, force) && plan_check_package_stamp(plan, package, ".tinx-built")) return true;
	if (!plan_install_package_dependencies(plan, package)) return false;
	if (!plan_install_package_build_dependencies(plan, package)) return false;
	if (!plan_add_configure_package(plan, package, force)) return false;
	if (package->build.count > 0 || (package->install.count > 0 && package->type == PACKAGE_HOST)) {
		return plan_add_action(plan, ACTION_BUILD, package->name, package);
	}
	return true;
}

static bool plan_is_package_installed(plan_t *plan, package_t *package) {
	switch (package->type) {
	case PACKAGE_HOST:
		// TODO : check package manager ?
		if (plan_check_package_stamp(plan, package, ".tinx-installed")) return true;
		break;
	case PACKAGE_TOOL:
		if (plan_check_tool_stamp(plan, package, ".tinx-installed")) return true;
		break;
	}
	return false;
}

static bool plan_is_package_pullable(plan_t *plan, package_t *package) {
	switch (package->type) {
	case PACKAGE_HOST:
		// TODO : check package manager ?
		return false;
	case PACKAGE_TOOL:;
		char package_path[PATH_MAX];
		if (!plan_get_package_package_path(plan, package, package_path, sizeof(package_path))) return false;

		const char *package_name = get_basename(package_path);
		return artifact_is_available(plan->config, package_name);
	default:
		return false;
	}
}

static bool plan_add_install_package(plan_t *plan, package_t *package, int force) {
	if (plan_has_action(plan, ACTION_INSTALL, package) || plan_has_action(plan, ACTION_PULL, package)) return true;
	if (!plan_install_package_dependencies(plan, package)) return false;
	if (!plan_force(ACTION_INSTALL, force) && plan_is_package_installed(plan, package)) return true;

	// TODO : do not autopull if requested in target list
	if (plan->config->auto_pull && plan_is_package_pullable(plan, package) && !plan_force(ACTION_BUILD, force)) {
		return plan_add_pull_package(plan, package, force);
	}

	if (!plan_install_package_build_dependencies(plan, package)) return false;
	if (package->type == PACKAGE_HOST && !plan_install_package_manager(plan)) return false;
	if (!plan_add_build_package(plan, package, force)) return false;
	if (package->install.count == 0) return true;
	return plan_add_action(plan, ACTION_INSTALL, package->name, package);
}

static bool plan_add_package_package(plan_t *plan, package_t *package, int force) {
	if (plan_has_action(plan, ACTION_PACKAGE, package)) return true;
	if (package->type == PACKAGE_HOST && !plan_install_package_manager(plan)) return false;
	if (!plan_add_install_package(plan, package, force)) return false;

	if (package->type == PACKAGE_HOST) {
		if (plan->config->site->package_manager.package.count <= 0) {
			error("cannot package without a package manager");
			return false;
		}
		// the build step already package
		return true;
	}

	char package_path[PATH_MAX];
	plan_get_package_package_path(plan, package, package_path, sizeof(package_path));
	if (!plan_force(ACTION_PACKAGE, force) && file_exist(package_path)) return true;
	return plan_add_action(plan, ACTION_PACKAGE, package->name, package);
}

static bool plan_add_pull_package(plan_t *plan, package_t *package, int force) {
	if (plan_has_action(plan, ACTION_PULL, package)) return true;
	if (plan_has_action(plan, ACTION_INSTALL, package)) return true;
	if (!plan_force(ACTION_PULL, force) && plan_is_package_installed(plan, package)) return true;
	if (package->type == PACKAGE_HOST && !plan_install_package_manager(plan)) return false;

	if (package->type == PACKAGE_HOST) {
		warning("pulling host packages is currently not supported");
		return true;
	}

	return plan_add_action(plan, ACTION_PULL, package->name, package);
}

static bool plan_install_task_dependencies(plan_t *plan, task_t *task) {
	utils_vector_typed_foreach (package_t *, dependency, &task->dependencies) {
		if (!plan_add_install_package(plan, *dependency, 0)) return false;
	}
	return true;
}

static bool plan_add_run_task(plan_t *plan, task_t *task) {
	if (plan_has_action(plan, ACTION_RUN, task)) return true;
	if (!plan_install_task_dependencies(plan, task)) return false;
	utils_vector_typed_foreach (task_t *, dependency, &task->task_dependencies) {
		if (!plan_add_run_task(plan, *dependency)) return false;
	}
	return plan_add_action(plan, ACTION_RUN, task->name, task);
}

static bool plan_add_target(plan_t *plan, target_t *target) {
	switch (target->action) {
	case ACTION_FETCH:
		return plan_add_fetch_source(plan, target->data, target->force);
	case ACTION_CHECKOUT:
		return plan_add_checkout_source(plan, target->data, target->force);
	case ACTION_PATCH:
		return plan_add_patch_source(plan, target->data, target->force);
	case ACTION_PREPARE:
		return plan_add_prepare_source(plan, target->data, target->force);
	case ACTION_CONFIGURE:
		return plan_add_configure_package(plan, target->data, target->force);
	case ACTION_BUILD:
		return plan_add_build_package(plan, target->data, target->force);
	case ACTION_INSTALL:
		return plan_add_install_package(plan, target->data, target->force);
	case ACTION_PACKAGE:
		return plan_add_package_package(plan, target->data, target->force);
	case ACTION_PULL:
		return plan_add_pull_package(plan, target->data, target->force);
	case ACTION_RUN:
		return plan_add_run_task(plan, target->data);
	default:
		return true;
	}
}

plan_t *plan_create(target_list_t *list) {
	plan_t *plan = xzalloc(sizeof(plan_t));
	utils_vector_init(&plan->actions, sizeof(plan_action_t));
	plan->config = list->config;
	utils_vector_typed_foreach (target_t, target, &list->targets) {
		if (!plan_add_target(plan, target)) {
			plan_free(plan);
			return NULL;
		}
	}
	return plan;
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
	case ACTION_PACKAGE:
		return "package";
	case ACTION_PULL:
		return "pull";
	case ACTION_RUN:
		return "run";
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

typedef const char *(*plan_get_var_t)(plan_t *plan, const char *name, void *data, char *buf, size_t buf_size);

static const char *plan_get_value(plan_t *plan, const char *name, plan_get_var_t get_var, void *data) {
	if (get_var) {
		char buf[PATH_MAX];
		const char *val = get_var(plan, name, data, buf, sizeof(buf));
		if (val) return val;
	}

	option_t *option = config_get_option(plan->config, name);
	if (option) return option->name;

	option_def_t *option_def = site_get_option_def(plan->config->site, name);
	if (option_def) return option_def->default_value;

	if (!strcmp(name, "top")) return plan->config->site_dir;
	if (!strcmp(name, "builds_dir")) return plan->config->build_dir;
	if (!strcmp(name, "sources_dir")) return plan->config->source_dir;
	if (!strcmp(name, "tools_dir")) return config_get_effective_tool_dir(plan->config);
	if (!strcmp(name, "packages_dir")) return plan->config->package_dir;
	if (!strcmp(name, "sysroot")) return config_get_effective_sysroot(plan->config);

	return NULL;
}

static char *plan_expand_string(plan_t *plan, const char *value, plan_get_var_t get_var, void *data) {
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
				const char *var_value = plan_get_value(plan, var_name, get_var, data);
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

static bool plan_add_tool_to_list(plan_t *plan, package_t *tool, utils_vector_t *list) {
	(void)plan;
	if (tool->type != PACKAGE_TOOL) return true;

	// is it already added ??
	utils_vector_typed_foreach (package_t *, current, list) {
		if (*current == tool) return true;
	}

	if (!utils_vector_push_back(list, &tool)) return false;
	utils_vector_typed_foreach (package_t *, dependency, &tool->dependencies) {
		if (!plan_add_tool_to_list(plan, *dependency, list)) return false;
	}
	return true;
}

static bool plan_add_tools_to_list(plan_t *plan, utils_vector_t *tools, utils_vector_t *list) {
	utils_vector_typed_foreach (package_t *, tool, tools) {
		if (!plan_add_tool_to_list(plan, *tool, list)) return false;
	}
	return true;
}

static bool plan_get_source_tools_list(plan_t *plan, source_t *source, utils_vector_t *list) {
	utils_vector_init(list, sizeof(package_t *));

	if (!plan_add_tools_to_list(plan, &source->build_dependencies, list)) {
		utils_vector_destroy(list);
		return false;
	}

	return true;
}

static bool plan_get_package_tools_list(plan_t *plan, package_t *package, utils_vector_t *list) {
	utils_vector_init(list, sizeof(package_t *));

	if (!plan_add_tools_to_list(plan, &package->build_dependencies, list)) goto error;
	if (!plan_add_tools_to_list(plan, &package->dependencies, list)) goto error;

	return true;

error:
	utils_vector_destroy(list);
	return false;
}

static bool plan_get_task_tools_list(plan_t *plan, task_t *task, utils_vector_t *list) {
	utils_vector_init(list, sizeof(package_t *));

	if (!plan_add_tools_to_list(plan, &task->dependencies, list)) {
		utils_vector_destroy(list);
		return false;
	}

	return true;
}

static bool plan_get_package_manager_tools_list(plan_t *plan, utils_vector_t *list) {
	utils_vector_init(list, sizeof(package_t *));

	if (!plan_add_tools_to_list(plan, &plan->config->site->package_manager.dependencies, list)) {
		utils_vector_destroy(list);
		return false;
	}

	return true;
}

static bool plan_add_tool_subdir_to_path(plan_t *plan, package_t *tool, const char *subdir, utils_string_t *path) {
	assert (tool->type == PACKAGE_TOOL);
	char tool_buf[PATH_MAX];
	const char *tool_dir = config_get_package_tool_dir(plan->config, tool, tool_buf, sizeof(tool_buf));

	char dir[PATH_MAX];
	snprintf(dir, sizeof(dir), "%s/%s", tool_dir, subdir);
	if (os_dir_exist(dir)) {
		return utils_string_append_cstr(path, dir) &&
			utils_string_append_char(path, ':');
	}
	return true;
}

static bool plan_add_tools_subdir_to_path(plan_t *plan, utils_vector_t *tools, const char *subdir, utils_string_t *path) {
	utils_vector_typed_foreach (package_t *, tool, tools) {
		if (!plan_add_tool_subdir_to_path(plan, *tool, subdir, path)) return false;
	}
	return true;
}

static bool plan_setup_path(plan_t *plan, utils_vector_t *tools, const char *name, const char *subdir, utils_vector_t *paths) {
	utils_string_t path;
	if (!utils_string_init_from_cstr(&path, name)) return false;
	if (!utils_string_append_char(&path, '=')) goto error;
	if (!plan_add_tools_subdir_to_path(plan, tools, subdir, &path)) goto error;
	
	const char *value = getenv(name);
	if (value && !utils_string_append_cstr(&path, value)) goto error;

	if (!string_vector_push_back(paths, (char*)utils_string_to_cstr(&path))) goto error;
	return true;
error:
	utils_string_destroy(&path);
	return false;
}

static bool plan_setup_paths(plan_t *plan, utils_vector_t *tools, utils_vector_t *paths) {
	string_vector_init(paths);
	if (!plan_setup_path(plan, tools, "PATH", "bin", paths)) goto error;
	if (!plan_setup_path(plan, tools, "LD_LIBRARY_PATH", "lib", paths)) goto error;
	if (!plan_setup_path(plan, tools, "ACLOCAL_PATH", "share/aclocal", paths)) goto error;

	// TODO : support others python versions
	if (!plan_setup_path(plan, tools, "PYTHONPATH", "lib/python3.14/site-packages", paths)) goto error;
	return true;
error:
	string_vector_destroy(paths);
	return false;
}

static bool plan_exec_command(plan_t *plan, const char *default_cwd, utils_vector_t *tools, command_t *command, plan_get_var_t get_var, void *data) {
	utils_vector_t args;
	string_vector_init(&args);
	if (!container_enter(plan->config->container, plan->config, &args)) goto free_args;

	utils_vector_typed_foreach (const char *, arg, &command->args) {
		char *value = plan_expand_string(plan, *arg, get_var, data);
		if (!value) goto free_args;
		if (!string_vector_push_back(&args, value)) goto free_args;
	}

	utils_vector_t env;
	string_vector_init(&env);
	utils_vector_typed_foreach (const char *, var, &command->env) {
		char *value = plan_expand_string(plan, *var, get_var, data);
		if (!value) goto free_env;
		if (!string_vector_push_back(&env, value)) goto free_env;
	}
	
	if (tools) {
		utils_vector_t paths;
		if (!plan_setup_paths(plan, tools, &paths)) goto free_env;
		utils_vector_typed_foreach (char *, path, &paths) {
			if (!string_vector_push_back(&env, *path)) {
				// TODO : fix env leak
				goto free_env;
			}
		}
		utils_vector_destroy(&paths);
	}
	
	char *cwd = NULL;
	if (command->cwd) {
		cwd = plan_expand_string(plan, command->cwd, get_var, data);
		if (!cwd) {
free_env:
			string_vector_destroy(&env);
free_args:
			string_vector_destroy(&args);
			return false;
		}
	}

	bool ret = os_exec(&args, &env, cwd ? cwd : default_cwd);
	string_vector_destroy(&args);
	string_vector_destroy(&env);
	free(cwd);
	return ret;
}

static bool plan_exec_commands(plan_t *plan, const char *default_cwd, utils_vector_t *tools, utils_vector_t *commands, plan_get_var_t get_var, void *data) {
	utils_vector_typed_foreach (command_t, command, commands) {
		if (!plan_exec_command(plan, default_cwd, tools, command, get_var, data)) return false;
	}
	return true;
}

static const char *plan_get_source_var(plan_t *plan, const char *name, void *data, char *buf, size_t buf_size) {
	source_t *source = data;
	if (!strcmp(name, "source_dir")) return config_get_source_dir(plan->config, source, buf, buf_size);
	if (!strcmp(name, "version")) return source->version;
	if (!strcmp(name, "revision")) return source->revision ? source->revision : "0";
	return NULL;
}

static bool plan_exec_source_commands(plan_t *plan, source_t *source, const char *default_cwd, utils_vector_t *commands) {
	utils_vector_t tools;
	if (!plan_get_source_tools_list(plan, source, &tools)) return false;
	bool status = plan_exec_commands(plan, default_cwd, &tools, commands, plan_get_source_var, source);
	utils_vector_destroy(&tools);
	return status;
}

static char *plan_expand_source_string(plan_t *plan, const char *string, source_t *source) {
	return plan_expand_string(plan, string, plan_get_source_var, source);
}

static bool plan_fetch_source(plan_t *plan, source_t *source) {
	char source_buf[PATH_MAX];
	const char *source_dir = config_get_source_dir(plan->config, source, source_buf, sizeof(source_buf));
	switch (source->type) {
	case SOURCE_GIT:;
		char *git = plan_expand_source_string(plan, source->git, source);
		if (!git) return false;

		if (!os_mkdir_parents(source_dir) ||
				// we use -b to avoid the warnings
				!os_simple_exec(source_dir, "git", "init", "-b", "master", NULL) ||
				(!os_simple_exec(source_dir, "git", "remote", "add", "origin", git, NULL) && !os_simple_exec(source_dir, "git", "remote", "set-url", "origin", git, NULL))) {
			free(git);
			return false;
		}
		free(git);
		char ref[256];
		if (source->tag) {
			char *tag = plan_expand_source_string(plan, source->tag, source);
			if (!tag) return false;
			snprintf(ref, sizeof(ref), "refs/tags/%s:refs/tags/%s", tag, tag);
			free(tag);
		} else {
			assert(source->commit);
			snprintf(ref, sizeof(ref), "%s", source->commit);
		}
		if (!os_simple_exec(source_dir, "git", "fetch", "--depth=1", "origin", ref, NULL)) return false;
		break;
	case SOURCE_TAR:;
		char *tar = plan_expand_source_string(plan, source->tar, source);
		if (!tar) return false;
		char tar_path[PATH_MAX];
		snprintf(tar_path, sizeof(tar_path), "%s/%s", plan->config->source_dir, get_basename(tar));
		if (!os_mkdir_parents(source_dir) ||
				!download(tar, tar_path)) {
			free(tar);
			return false;
		}
		free(tar);
		sha256_hash_t hash;
		FILE *tar_file = xfopen(tar_path, "r");
		if (!tar_file) return false;
		if (!sha256_hash(tar_file, &hash)) {
			error("failed to compute hash of '%s'", tar_path);
			fclose(tar_file);
			return false;
		}
		fclose(tar_file);
		if (source->hash) {
			if (!sha256_hash_check(&hash, source->hash)) {
				error("tar for source '%s' did not match specified hash", source->name);
				return false;
			}
		} else {
			char buf[65];
			sha256_hash_print(buf, sizeof(buf), &hash);
			warning("got hash %s for source '%s'", buf, source->name);
		}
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
		if (source->tag) {
			char *tag = plan_expand_source_string(plan, source->tag, source);
			bool status = os_simple_exec(source_dir, "git", "checkout", "--detach", tag, NULL);
			free(tag);
			if (!status) return false;
		} else {
			if (!os_simple_exec(source_dir, "git", "checkout", "--detach", source->commit, NULL)) return false;
		}
		break;
	case SOURCE_TAR:;
		char *tar = plan_expand_source_string(plan, source->tar, source);
		if (!tar) return false;

		char tar_path[PATH_MAX];
		snprintf(tar_path, sizeof(tar_path), "%s/%s", plan->config->source_dir, get_basename(tar));
		free(tar);

		if (source->subdir) {
			char *subdir = plan_expand_source_string(plan, source->subdir, source);
			if (!subdir) return false;

			char tmp_dir[PATH_MAX];
			snprintf(tmp_dir, sizeof(tmp_dir), "%s/%s-tmp", plan->config->source_dir, source->dir);
			if (!os_mkdir_parents(tmp_dir)) {
				free(subdir);
				return false;
			}

			if (!extract(tmp_dir,  tar_path, subdir)) {
				free(subdir);
				os_remove(tmp_dir);
				return false;
			}
			
			char subdir_path[PATH_MAX];
			snprintf(subdir_path, sizeof(subdir_path), "%s/%s", tmp_dir, subdir);
			free(subdir);
			// HACK : keep the fetched stamp
			if (plan_check_source_stamp(plan, source, ".tinx-fetched")) {
				char checked_path[PATH_MAX];
				snprintf(checked_path, sizeof(checked_path), "%s/.tinx-checked", source_dir);
				if (!os_touch(checked_path)) {
					os_remove(tmp_dir);
					return false;
				}
			}
			os_remove(source_dir);
			if (!os_rename(subdir_path, source_dir)) {
				os_remove(tmp_dir);
				return false;
			}
			os_remove(tmp_dir);
		} else {
			if (!extract(source_dir, tar_path, NULL)) return false;
		}
		break;
	}

	char checked_path[PATH_MAX];
	snprintf(checked_path, sizeof(checked_path), "%s/.tinx-checked", source_dir);
	return os_touch(checked_path);
}

static bool plan_patch_source(plan_t *plan, source_t *source) {
	char source_buf[PATH_MAX];
	const char *source_dir = config_get_source_dir(plan->config, source, source_buf, sizeof(source_buf));

	utils_vector_typed_foreach (char *, patch, &source->patches) {
		char *path = plan_expand_source_string(plan, *patch, source);
		if (!path) return false;
		bool status = os_simple_exec(source_dir, "patch", "-ruN", "-f", "-p1", "-i", path, NULL);
		free(path);
		if (!status) return false;
	}

	char patched_path[PATH_MAX];
	snprintf(patched_path, sizeof(patched_path), "%s/.tinx-patched", source_dir);
	return os_touch(patched_path);
}

static bool plan_prepare_source(plan_t *plan, source_t *source) {
	char source_buf[PATH_MAX];
	const char *source_dir = config_get_source_dir(plan->config, source, source_buf, sizeof(source_buf));

	if (!plan_exec_source_commands(plan, source, source_dir, &source->prepare)) return false;

	char prepared_path[PATH_MAX];
	snprintf(prepared_path, sizeof(prepared_path), "%s/.tinx-prepared", source_dir);
	return os_touch(prepared_path);
}

static const char *plan_get_package_var(plan_t *plan, const char *name, void *data, char *buf, size_t buf_size) {
	package_t *package = data;
	if (package->source && !strcmp(name, "source_dir")) return config_get_source_dir(plan->config, package->source, buf, buf_size);
	if (!strcmp(name, "build_dir")) return config_get_package_build_dir(plan->config, package, buf, buf_size);
	if (!strcmp(name, "package")) return package->name;
	if (!strcmp(name, "version")) {
		if (package->version) {
			return package->version;
		} else if (package->source && package->source->version) {
			return package->source->version;
		} else {
			return "0.0.0";
		}
	}
	if (!strcmp(name, "revision")) {
		if (package->revision) {
			return package->revision;
		} else if (package->source && package->source->revision) {
			return package->source->revision;
		} else {
			return "0";
		}
	}
	if (!strcmp(name, "parallelism")) {
		snprintf(buf, buf_size, "%ld", plan->config->parallelism ? plan->config->parallelism : os_get_nproc());
		return buf;
	}
	if (!strcmp(name, "dependencies")) {
		utils_vector_typed_foreach (char *, dependency, &package->dependencies_names) {
			int ret = snprintf(buf, buf_size, "%s ", *dependency);
			if (ret < 0 || buf_size <= (size_t)ret) {
				buf_size = 0;
			} else {
				buf_size -= ret;
				buf += ret;
			}
		}
		snprintf(buf, buf_size, "");
		return buf;
	}
	
	switch (package->type) {
	case PACKAGE_HOST:
		if (!strcmp(name, "destdir")) return config_get_package_dir(plan->config, package, buf, buf_size);
		break;
	case PACKAGE_TOOL:
		if (!strcmp(name, "prefix")) return config_get_package_effective_tool_dir(plan->config, package, buf, buf_size);
		if (!strcmp(name, "destdir")) return "";
		break;
	}
	return NULL;
}

static bool plan_exec_package_commands(plan_t *plan, package_t *package, const char *default_cwd, utils_vector_t *commands) {
	utils_vector_t tools;
	if (!plan_get_package_tools_list(plan, package, &tools)) return false;
	bool status = plan_exec_commands(plan, default_cwd, &tools, commands, plan_get_package_var, package);
	utils_vector_destroy(&tools);
	return status;
}

static bool plan_exec_package_manager_commands(plan_t *plan, package_t *package, const char *default_cwd, utils_vector_t *commands) {
	utils_vector_t tools;
	if (!plan_get_package_manager_tools_list(plan, &tools)) return false;
	bool status = plan_exec_commands(plan, default_cwd, &tools, commands, plan_get_package_var, package);
	utils_vector_destroy(&tools);
	return status;
}

static bool plan_configure_package(plan_t *plan, package_t *package) {
	char build_buf[PATH_MAX];
	const char *build_dir = config_get_package_build_dir(plan->config, package, build_buf, sizeof(build_buf));

	if (!os_mkdir_parents(build_dir)) return false;
	if (!plan_exec_package_commands(plan, package, build_dir, &package->configure)) return false;

	char configured_path[PATH_MAX];
	snprintf(configured_path, sizeof(configured_path), "%s/.tinx-configured", build_dir);
	return os_touch(configured_path);
}

static bool plan_build_package(plan_t *plan, package_t *package) {
	char build_buf[PATH_MAX];
	const char *build_dir = config_get_package_build_dir(plan->config, package, build_buf, sizeof(build_buf));

	if (!os_mkdir_parents(build_dir)) return false;
	if (!plan_exec_package_commands(plan, package, build_dir, &package->build)) return false;

	if (package->type == PACKAGE_HOST) {
		// install to staging dir
		char package_buf[PATH_MAX];
		const char *package_dir = config_get_package_dir(plan->config, package, package_buf, sizeof(package_buf));
		if (!os_mkdir_parents(package_dir)) return false;
		if (!plan_exec_package_commands(plan, package, build_dir, &package->install)) return false;

		// build the package with the package manager if necessary
		if (plan->config->site->package_manager.package.count > 0) {
			if (!plan_exec_package_manager_commands(plan, package, build_dir, &plan->config->site->package_manager.package)) return false;
		}
	}

	char built_path[PATH_MAX];
	snprintf(built_path, sizeof(built_path), "%s/.tinx-built", build_dir);
	return os_touch(built_path);
}

static bool plan_install_package_tool(plan_t *plan, package_t *package) {
	char build_buf[PATH_MAX];
	const char *build_dir = config_get_package_build_dir(plan->config, package, build_buf, sizeof(build_buf));

	char tool_buf[PATH_MAX];
	const char *tool_dir = config_get_package_tool_dir(plan->config, package, tool_buf, sizeof(tool_buf));

	if (!os_mkdir_parents(build_dir)) return false;
	if (!os_mkdir_parents(tool_dir)) return false;
	if (!plan_exec_package_commands(plan, package, build_dir, &package->install)) return false;

	char installed_path[PATH_MAX];
	snprintf(installed_path, sizeof(installed_path), "%s/.tinx-installed", tool_dir);
	return os_touch(installed_path);
}

static bool plan_install_package_host(plan_t *plan, package_t *package) {
	char build_buf[PATH_MAX];
	const char *build_dir = config_get_package_build_dir(plan->config, package, build_buf, sizeof(build_buf));

	if (plan->config->site->package_manager.install.count > 0) { 
		// install the package with package manager
		if (!plan_exec_package_manager_commands(plan, package, build_dir, &plan->config->site->package_manager.install)) return false;
	} else {
		// simply copy from staging
		char package_buf[PATH_MAX];
		const char *package_dir = config_get_package_dir(plan->config, package, package_buf, sizeof(package_buf));
		if (!os_mkdir_parents(package_dir)) return false;
		if (!os_copy(package_dir, plan->config->sysroot)) return false;
	}

	char installed_path[PATH_MAX];
	snprintf(installed_path, sizeof(installed_path), "%s/.tinx-installed", build_dir);
	return os_touch(installed_path);
}

static bool plan_install_package(plan_t *plan, package_t *package) {
	switch (package->type) {
	case PACKAGE_HOST:
		return plan_install_package_host(plan, package);
	case PACKAGE_TOOL:
		return plan_install_package_tool(plan, package);
	default:
		return true;
	}
}

static bool plan_package_package_tool(plan_t *plan, package_t *package) {
	char package_buf[PATH_MAX];
	const char *package_path = plan_get_package_package_path(plan, package, package_buf, sizeof(package_buf));

	return os_simple_exec(plan->config->tool_dir, "tar", "cf", package_path, package->name, NULL);
}

static bool plan_package_package(plan_t *plan, package_t *package) {
	switch (package->type) {
	case PACKAGE_HOST:
		// the package should already be ready by stage built
		return true;
	case PACKAGE_TOOL:
		return plan_package_package_tool(plan, package);
	default:
		return true;
	}
}

static bool plan_pull_package_tool(plan_t *plan, package_t *package) {
	char package_path[PATH_MAX];
	if (!plan_get_package_package_path(plan, package, package_path, sizeof(package_path))) return false;

	const char *package_name = get_basename(package_path);

	if (!artifact_download(plan->config, package_name)) return false;
	if (!artifact_extract(plan->config, plan->config->tool_dir, package_name, package->name)) return false;

	return true;
}

static bool plan_pull_package(plan_t *plan, package_t *package) {
	switch (package->type) {
	case PACKAGE_HOST:
		warning("pulling host packages is currently unsupported");
		return true;
	case PACKAGE_TOOL:
		return plan_pull_package_tool(plan, package);
	default:
		return true;
	}
}

static bool plan_exec_task_commands(plan_t *plan, task_t *task, const char *default_cwd, utils_vector_t *commands) {
	utils_vector_t tools;
	if (!plan_get_task_tools_list(plan, task, &tools)) return false;
	bool status = plan_exec_commands(plan, default_cwd, &tools, commands, NULL, task);
	utils_vector_destroy(&tools);
	return status;
}

static bool plan_run_task(plan_t *plan, task_t *task) {
	return plan_exec_task_commands(plan, task, NULL, &task->commands);
}

static bool plan_action_execute(plan_t *plan, plan_action_t *plan_action, size_t index, size_t total) {
	fprintf(stderr, "[%zu/%zu] %s %s\n", index + 1, total, action_to_string(plan_action->action), plan_action->subject);

	switch (plan_action->action) {
	case ACTION_FETCH:
		return plan_fetch_source(plan, plan_action->data);
	case ACTION_CHECKOUT:
		return plan_checkout_source(plan, plan_action->data);
	case ACTION_PATCH:
		return plan_patch_source(plan, plan_action->data);
	case ACTION_PREPARE:
		return plan_prepare_source(plan, plan_action->data);
	case ACTION_CONFIGURE:
		return plan_configure_package(plan, plan_action->data);
	case ACTION_BUILD:
		return plan_build_package(plan, plan_action->data);
	case ACTION_INSTALL:
		return plan_install_package(plan, plan_action->data);
	case ACTION_PACKAGE:
		return plan_package_package(plan, plan_action->data);
	case ACTION_PULL:
		return plan_pull_package(plan, plan_action->data);
	case ACTION_RUN:
		return plan_run_task(plan, plan_action->data);
	default:
		fprintf(stderr, "TODO : %s\n", action_to_string(plan_action->action));
		return true;
	}
}

bool plan_execute(plan_t *plan) {
	// make the tools dir and sysroot from the start as pretty much everything need it
	// because of the container
	if (!os_mkdir_parents(plan->config->tool_dir)) return false;
	if (!os_mkdir_parents(plan->config->sysroot)) return false;
	if (!container_init(plan->config->container, plan->config)) return false;
	utils_vector_typed_indexed_foreach (plan_action_t, plan_action, i, &plan->actions) {
		if (!plan_action_execute(plan, plan_action, i, plan->actions.count)) return false;
	}
	return true;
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
