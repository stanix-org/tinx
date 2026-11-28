#include <tinx.h>
#include <unistd.h>

void help(void) {
	puts("usage : tinx [-C dir] COMMAND [ARGS]");
	puts("-C : specify the build directory");
	puts("init : initalize a build directory");
}

int main(int argc, char **argv) {
	int i = 1;
	while (i < argc) {
		if (!strcmp(argv[i], "-C")) {
			i++;
			if (i >= argc) {
				error("-C require an argument");
			}
			i++;
		} else {
			break;
		}
	}

	if (i >= argc) {
		help();
		return 1;
	}

	config_t *config = NULL;
	if (file_exist("config.toml")) {
		config = config_load("config.toml");
	}

	// outside init all commands need a config
	if (!strcmp(argv[i], "init")) {
		if (i + 1 >= argc) {
			error("init requires an argument");
			return 1;
		}
		if (config) {
			error("build directory already initalized, use --reinit");
			return 1;
		}
		config = config_create(argv[i + 1]);
		config_write(config, "config.toml");
		return 0;
	} else if (!config) {
		error("no config.toml found");
		return 1;
	}

	printf("author is %s\n", config->site->author.name);
	config_free(config);
}
