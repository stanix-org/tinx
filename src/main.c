#include <tinx.h>
#include <unistd.h>

void help(void) {
	puts("usage : tinx [OPTIONS] COMMAND [ARGS]");
	puts("-C dir       : specify the build directory");
	puts("--reinit     : reinitalize a build directory");
	puts("--repository : specify a repository");
	puts("init SITE [SITE-OPTIONS] : initalize a build directory");
	puts("check                    : check if the build directory and site are valid");
}

static int init(config_t *config) {
	config_write(config, "config.toml");
	return 0;
}

static int check(config_t *config) {
	// the parser already checked a lot of stuff
	int ret = 0;
	
	// check patches
	utils_vector_typed_foreach (source_t, source, &config->site->sources) {
		utils_vector_typed_foreach (char *, patch_path, &source->patches) {
			if (!file_exist(*patch_path)) {
				error("patch '%s' of source '%s' does not exist", *patch_path, source->name);
				ret = 1;
			}
		}
	}
	return ret;
}

int main(int argc, char **argv) {
	int reinit = 0;
	int i = 1;
	const char *repository = NULL;
	while (i < argc) {
		if (!strcmp(argv[i], "-C")) {
			i++;
			if (i >= argc) {
				error("-C require an argument");
			}
			change_cwd(argv[i]);
			i++;
		} else if (!strcmp(argv[i], "--repository")) {
			i++;
			if (i >= argc) {
				error("--repository require an argument");
			}
			repository = argv[i];
			i++;
		} else if (!strcmp(argv[i], "--reinit")) {
			reinit = 1;
			i++;
		} else {
			break;
		}
	}

	if (i >= argc) {
		help();
		return 1;
	}
	
	const char *command = argv[i];

	config_t *config = NULL;
	if (file_exist("config.toml")) {
		config = config_parse("config.toml");
	}

	// except init every command need a config
	if (!strcmp(command, "init")) {
		if (!config) {
			if (!config && i + 1 >= argc) {
				error("init requires an argument when initalizing a new build directory");
				return 1;
			}
			config = config_create(argv[i + 1]);
		} else if (!reinit) {
			error("build directory already initalized, use --reinit");
			return 1;
		} else if (i + 1 < argc) {
			config_set_site_dir(config, argv[i + 1]);
		}
	} else if (!config) {
		error("no config.toml found");
		return 1;
	}

	config_load(config);

	if (repository) config_set_repository(config, repository);

	if (!strcmp(command, "init")) {
		return init(config);
	} else if (!strcmp(command, "check")) {
		return check(config);
	} else if (!strcmp(command, "test")) {
		plan_t *plan = plan_create();
		plan_add_source(plan, config, site_get_source(config->site, "sdl3"), ACTION_PREPARE);
		plan_print(plan);
		plan_execute(plan);
	}

	printf("author is %s\n", config->site->author.name);
	config_free(config);
}
