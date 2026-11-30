#include <tinx.h>
#include <limits.h>
#include <assert.h>

// TODO : circular dependency detection

plan_t *plan_create(void) {
	plan_t *plan = xzalloc(sizeof(plan_t));
	utils_vector_init(&plan->actions, sizeof(plan_action_t));
	return plan;
}

int plan_add_action(plan_t *plan, config_t *config, int action, const char *subject, utils_vector_t *commands, size_t commands_count) {
	plan_action_t plan_action = {
		.action         = action,
		.subject        = xstrdup(subject),
		.commands_count = commands_count,
		.commands        = xzalloc(sizeof(utils_vector_t) * commands_count),
	};

	for (size_t i = 0; i < commands_count; i++) {
		string_vector_copy(&plan_action.commands[i], &commands[i]);
	}
	utils_vector_push_back(&plan->actions, &plan_action);
	return 0;
}

int plan_add_command(plan_t *plan, config_t *config, int action, const char *subject, const char *arg, ...) {
	utils_vector_t command;
	string_vector_init(&command);
	va_list args;
	va_start(args, arg);
	while (arg) {
		string_vector_push_back(&command, (char*)arg);
		arg = va_arg(args, const char *);
	}
	va_end(args);

	int ret = plan_add_action(plan, config, action, subject, &command, 1);
	utils_vector_destroy(&command);
	return ret;
}

int plan_add_commands(plan_t *plan, config_t *config, int action, const char *subject, const char *arg, ...) {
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

	int ret = plan_add_action(plan, config, action, subject, commands.data, commands.count);
	utils_vector_typed_foreach (utils_vector_t, command, &commands) {
		utils_vector_destroy(command);
	}
	utils_vector_destroy(&commands);
	return ret;
}

static int plan_install_source_build_dependencies(plan_t *plan, config_t *config, source_t *source) {
	utils_vector_typed_foreach (package_t *, build_dependency, &source->build_dependencies) {
		if (plan_add_package(plan, config, *build_dependency, ACTION_INSTALL) < 0) return -1;
	}
	return 0;
}

static int plan_fetch_source(plan_t *plan, config_t *config, source_t *source) {
	switch (source->type) {
	case SOURCE_GIT:;
		char ref[256];
		if (source->tag) {
			snprintf(ref, sizeof(ref), "refs/tags/%s:refs/tags/%s", source->tag, source->tag);
		} else {
			assert(source->commit);
			snprintf(ref, sizeof(ref), "refs/tags/%s", source->commit);
		}
		plan_add_commands(plan, config, ACTION_FETCH, source->name,
			"git", "-C", "${source_dir}", "init", NULL,
			"git", "-C", "${source_dir}", "remote", "add", "origin", source->git, NULL,
			"git", "-C", "${source_dir}", "fetch", "--depth=1", "origin", ref, NULL,
			NULL);
		break;
	case SOURCE_TAR:;
		char tar_path[PATH_MAX];
		snprintf(tar_path, sizeof(tar_path), "%s/%s", config->source_dir, get_basename(source->tar));
		plan_add_command(plan, config, ACTION_FETCH, source->name, "curl", "-L", "-o", tar_path, source->tar, NULL);
		// TODO : check sum
		break;
	}
	return 0;
}

static int plan_checkout_source(plan_t *plan, config_t *config, source_t *source) {
	if (plan_fetch_source(plan, config, source) < 0) return -1;

	switch (source->type) {
	case SOURCE_GIT:
		plan_add_command(plan, config, ACTION_CHECKOUT, source->name, "git", "-C", "${source_dir}", "checkout", "--detach", source->tag ? source->tag : source->commit, NULL);
		break;
	}
	return 0;
}

static int plan_patch_source(plan_t *plan, config_t *config, source_t *source) {
	if (plan_checkout_source(plan, config, source) < 0) return -1;
		// TODO : apply patches
		// patch -d "$SOURCE_DIR" -ruN -f -p1 -i "$PATCH"
	return 0;
}

static int plan_prepare_source(plan_t *plan, config_t *config, source_t *source) {
	plan_install_source_build_dependencies(plan, config, source);

	if (plan_patch_source(plan, config, source) < 0) return -1;
	if (source->prepare.count > 0) plan_add_action(plan, config, ACTION_PREPARE, source->name, &source->prepare, 1);
	return 0;
}

int plan_add_source(plan_t *plan, config_t *config, source_t *source, int action) {
	switch (action) {
	case ACTION_FETCH:
		return plan_fetch_source(plan, config, source);
	case ACTION_CHECKOUT:
		return plan_checkout_source(plan, config, source);
	case ACTION_PATCH:
		return plan_patch_source(plan, config, source);
	case ACTION_PREPARE:
		return plan_prepare_source(plan, config, source);
	}
	return 0;
}

static int plan_install_package_build_dependencies(plan_t *plan, config_t *config, package_t *package) {
	utils_vector_typed_foreach (package_t *, build_dependency, &package->build_dependencies) {
		if (plan_add_package(plan, config, *build_dependency, ACTION_INSTALL) < 0) return -1;
	}
	return 0;
}

static int plan_install_package_dependencies(plan_t *plan, config_t *config, package_t *package) {
	utils_vector_typed_foreach (package_t *, dependency, &package->dependencies) {
		if (plan_add_package(plan, config, *dependency, ACTION_INSTALL) < 0) return -1;
	}
	return 0;
}

static int plan_configure_package(plan_t *plan, config_t *config, package_t *package) {
	if (plan_install_package_build_dependencies(plan, config, package) < 0) return -1;
	if (plan_install_package_dependencies(plan, config, package) < 0) return -1;
	// TODO : use build system
	if (package->configure.count > 0) plan_add_action(plan, config, ACTION_CONFIGURE, package->name, &package->configure, 1);
	return 0;
}

static int plan_build_package(plan_t *plan, config_t *config, package_t *package) {
	if (plan_configure_package(plan, config, package) < 0) return -1;
	// TODO : use build system
	if (package->build.count > 0) plan_add_action(plan, config, ACTION_BUILD, package->name, &package->build, 1);
	return 0;
}

int plan_add_package(plan_t *plan, config_t *config, package_t *package, int action) {
	switch (action) {
	case ACTION_CONFIGURE:
		return plan_configure_package(plan, config, package);
	case ACTION_BUILD:
		return plan_build_package(plan, config, package);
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

static int plan_action_execute(plan_action_t *plan_action) {
	// TODO : actually execute
	for (size_t i = 0; i < plan_action->commands_count; i++) {
		utils_vector_typed_foreach (char *, arg, &plan_action->commands[i]) {
			fprintf(stderr, "%s ", *arg);
		}
		fprintf(stderr, "\n");
	}
	return 0;
}

int plan_execute(plan_t *plan) {
	utils_vector_typed_foreach (plan_action_t, plan_action, &plan->actions) {
		if (plan_action_execute(plan_action) < 0) return -1;
	}
	return 0;
}

void plan_free(plan_t *plan) {
	// TODO
}
