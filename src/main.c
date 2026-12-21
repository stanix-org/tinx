#include <tinx.h>
#include <unistd.h>

void help(void) {
	puts("usage : tinx [OPTIONS] COMMAND [ARGS]");
	puts("options :");
	puts("-C dir         : specify the build directory");
	puts("--reinit       : reinitalize a build directory");
	puts("--repository   : specify a repository");
	puts("--artifact-url URL to pull build artifacts from");
	puts("--container    : specify a container (proot, root or none)");
	puts("--parallelism  : number of parallel processes to run (0 for the number of cpus)");
	puts("--auto-pull    : enable automatically pull packages");
	puts("--refetch               : force a refetch");
	puts("--recheckout            : force a recheckout");
	puts("--reprepare             : force a reprepare");
	puts("--reconfigure           : force a reconfigure");
	puts("--rebuild               : force a rebuild");
	puts("--reinstall             : force a reinstall");
	puts("--repackage             : force a repackage");
	puts("--dry-run               : print the plan without executing it");
	puts("commands:");
	puts("init SITE [SITE-OPTIONS] : initalize a build directory");
	puts("check                    : check if the build directory and site are valid");
	puts("fetch   SOURCE...        : fetch sources");
	puts("checkout SOURCE...       : checkout sources");
	puts("patch SOURCE...          : patch sources");
	puts("prepare SOURCE...        : prepare sources");
	puts("configure PACKAGE...     : configure packages");
	puts("build PACKAGE...         : build packages");
	puts("install PACKAGE...       : install packages");
	puts("package PACKAGE...       : pack packages");
	puts("run TASK...              : run tasks");
	puts("gc                       : clear caches and temporary files");
}

static int init(config_t *config) {
	config_write(config, "config.toml");
	return 0;
}

static int check(config_t *config) {
	// the parser already checked a lot of stuff
	return 0;
}

static int do_plan(target_list_t *list, bool dry_run) {
	plan_t *plan = plan_create(list);
	if (!plan) return 1;
	plan_print(plan);
	int ret = 0;
	if (!dry_run) {
		if (!plan_execute(plan)) ret = 1;
	}
	plan_free(plan);
	return ret;
}

static int do_source(config_t *config, int action, int argc, char **argv, int force, bool dry_run) {
	target_list_t *list = target_list_new(config);
	for (int i = 0; i < argc; i++) {
		source_t *source = site_get_source(config->site, argv[i]);
		if (!source) {
			error("unknown source '%s'", argv[i]);
			return 1;
		}
		if (!target_list_add_source(list, source, action, force)) return 1;
	}
	int ret = do_plan(list, dry_run);
	target_list_free(list);
	return ret;
}

static int do_package(config_t *config, int action, int argc, char **argv, int force, bool dry_run) {
	target_list_t *list = target_list_new(config);
	for (int i = 0; i < argc; i++) {
		package_t *package = site_get_package(config->site, argv[i]);
		if (!package) {
			error("unknown package '%s'", argv[i]);
			return 1;
		}
		if (!target_list_add_package(list, package, action, force)) return 1;
	}
	int ret = do_plan(list, dry_run);
	target_list_free(list);
	return ret;
}

static int do_task(config_t *config, int action, int argc, char **argv, bool dry_run) {
	target_list_t *list = target_list_new(config);
	for (int i = 0; i < argc; i++) {
		task_t *task = site_get_task(config->site, argv[i]);
		if (!task) {
			error("unknown task '%s'", argv[i]);
			return 1;
		}
		if (!target_list_add_task(list, task, action)) return 1;
	}
	int ret = do_plan(list, dry_run);
	target_list_free(list);
	return ret;
}

static void raise_force(int action, int *force) {
	if (!*force || *force > action) {
		*force = action;
	}
}

int main(int argc, char **argv) {
	int reinit = 0;
	int i = 1;
	const char *repository = NULL;
	const char *artifact_url = NULL;
	container_t *container = NULL;
	long parallelism = -1;
	int force = 0;
	bool auto_pull = false;
	bool dry_run = false;
	while (i < argc) {
		if (!strcmp(argv[i], "-C")) {
			i++;
			if (i >= argc) {
				error("-C require an argument");
				return 1;
			}
			os_change_cwd(argv[i]);
			i++;
		} else if (!strcmp(argv[i], "--repository")) {
			i++;
			if (i >= argc) {
				error("--repository require an argument");
				return 1;
			}
			repository = argv[i];
			i++;
		} else if (!strcmp(argv[i], "--artifact-url")) {
			i++;
			if (i >= argc) {
				error("--artifact-url require an argument");
				return 1;
			}
			artifact_url = argv[i];
			i++;
		} else if (!strcmp(argv[i], "--container")) {
			i++;
			if (i >= argc) {
				error("--container require an argument");
				return 1;
			}
			container = container_get(argv[i]);
			if (!container) {
				error("invalid container '%s'", argv[i]);
				return 1;
			}
			i++;
		} else if (!strcmp(argv[i], "--parallelism")) {
			i++;
			if (i >= argc) {
				error("--parallelism require an argument");
				return 1;
			}
			char *end;
			parallelism = strtol(argv[i], &end, 10);
			if (*end || end == argv[i] || parallelism < 0) {
				error("invalid parallelism '%s'", argv[i]);
				return 1;
			}
			i++;
		} else if (!strcmp(argv[i], "--auto-pull")) {
			auto_pull = true;
			i++;
		} else if (!strcmp(argv[i], "--reinit")) {
			reinit = 1;
			i++;
		} else if (!strcmp(argv[i], "--refetch")) {
			raise_force(ACTION_FETCH, &force);	
			i++;
		} else if (!strcmp(argv[i], "--recheckout")) {
			raise_force(ACTION_CHECKOUT, &force);	
			i++;
		} else if (!strcmp(argv[i], "--reprepare")) {
			raise_force(ACTION_FETCH, &force);	
			i++;
		} else if (!strcmp(argv[i], "--reconfigure")) {
			raise_force(ACTION_CONFIGURE, &force);	
			i++;
		} else if (!strcmp(argv[i], "--rebuild")) {
			raise_force(ACTION_BUILD, &force);	
			i++;
		} else if (!strcmp(argv[i], "--reinstall")) {
			raise_force(ACTION_INSTALL, &force);	
			i++;
		} else if (!strcmp(argv[i], "--repackage")) {
			raise_force(ACTION_PACKAGE, &force);	
			i++;
		} else if (!strcmp(argv[i], "--dry-run")) {
			dry_run = true;
			i++;
		} else {
			break;
		}
	}

	if (i >= argc) {
		help();
		return 1;
	}
	
	const char *command = argv[i++];

	config_t *config = NULL;
	if (file_exist("config.toml")) {
		config = config_parse("config.toml");
	}

	// except init every command need a config
	if (!strcmp(command, "init")) {
		if (!config) {
			if (!config && i >= argc) {
				error("init requires an argument when initalizing a new build directory");
				return 1;
			}
			config = config_create(argv[i], ".");
		} else if (!reinit) {
			error("build directory already initalized, use --reinit");
			return 1;
		} else if (i < argc) {
			config_set_site_dir(config, argv[i]);
		}
	} else if (!config) {
		error("no config.toml found");
		return 1;
	}

	config_load(config);

	if (repository) config_set_repository(config, repository);
	if (artifact_url) config_set_artifact_url(config, artifact_url);
	if (container) config_set_container(config, container);
	if (parallelism != -1) config->parallelism = parallelism;
	if (auto_pull) config->auto_pull = auto_pull;

	if (!config->container) {
		warning("not using a container, pulling build tools won't work");
		warning("to use a container use 'tinx --reinit --container proot init'");
	}

	if (!strcmp(command, "init")) {
		return init(config);
	} else if (!strcmp(command, "check")) {
		return check(config);
	} else if (!strcmp(command, "fetch")) {
		return do_source(config, ACTION_FETCH, argc - i, &argv[i], force, dry_run);
	} else if (!strcmp(command, "checkout")) {
		return do_source(config, ACTION_CHECKOUT, argc - i, &argv[i], force, dry_run);
	} else if (!strcmp(command, "patch")) {
		return do_source(config, ACTION_PATCH, argc - i, &argv[i], force, dry_run);
	} else if (!strcmp(command, "prepare")) {
		return do_source(config, ACTION_PREPARE, argc - i, &argv[i], force, dry_run);
	} else if (!strcmp(command, "configure")) {
		return do_package(config, ACTION_CONFIGURE, argc - i, &argv[i], force, dry_run);
	} else if (!strcmp(command, "build")) {
		return do_package(config, ACTION_BUILD, argc - i, &argv[i], force, dry_run);
	} else if (!strcmp(command, "install")) {
		return do_package(config, ACTION_INSTALL, argc - i, &argv[i], force, dry_run);
	} else if (!strcmp(command, "package")) {
		return do_package(config, ACTION_PACKAGE, argc - i, &argv[i], force, dry_run);
	} else if (!strcmp(command, "pull")) {
		return do_package(config, ACTION_PULL, argc - i, &argv[i], force, dry_run);
	} else if (!strcmp(command, "run")) {
		return do_task(config, ACTION_RUN, argc - i, &argv[i], dry_run);
	} else if (!strcmp(command, "gc")) {
		return artifact_clear_cache(config);
	} else {
		error("unknown command '%s'", command);
		return 1;
	}

	config_free(config);
	return 0;
}
