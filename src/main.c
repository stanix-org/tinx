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
		config_write(config, "config.toml");
		return 0;
	} else if (!strcmp(command, "check")) {
		// if we've reached this point it's valid
		return 0;
	}

	printf("author is %s\n", config->site->author.name);
	config_free(config);
}
