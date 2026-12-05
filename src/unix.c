#include <tinx.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <string.h>
#include <errno.h>
#include <dirent.h>

bool os_touch(const char *path) {
	FILE *file = fopen(path, "w");
	if (!file) {
		error("%s : %s", path, strerror(errno));
		return false;
	}
	return true;
}

bool os_dir_exist(const char *path) {
	DIR *dir = opendir(path);
	if (dir) {
		closedir(dir);
		return true;
	}
	return false;
}

bool os_change_cwd(const char *path) {
	if (chdir(path) < 0) {
		error("%s : %s", path, strerror(errno));
		return false;
	}
	return true;
}

const char *os_get_cwd(char *buf, size_t buf_size) {
	if (!getcwd(buf, buf_size)) {
		error("getcwd : %s", strerror(errno));
		return NULL;
	}
	return buf;
}

long os_get_nproc(void) {
#ifdef _SC_NPROCESSORS_ONLN
	return sysconf(_SC_NPROCESSORS_ONLN);
#else
	return 1;
#endif
}

bool os_mkdir_parents(const char *path) {
	char buf[PATH_MAX];
	snprintf(buf, sizeof(buf), "%s", path);

	char *dirs[PATH_MAX/2];
	size_t dirs_count = 0;

	for (size_t i = 0; buf[i]; i++) {
		if (i < 1 || buf[i] != '/' || !buf[i + 1] || buf[i + 1] == '/') continue;
		dirs[dirs_count++] = xstrndup(path, i);
	}
	dirs[dirs_count++] = xstrdup(path);

	bool ret = true;

	for (size_t i = 0; i < dirs_count; i++) {
		if (mkdir(dirs[i], 0777) < 0 && errno != EEXIST) {
			error("%s : %s", dirs[i], strerror(errno));
			ret = false;
			break;
		}
	}

	for (size_t i = 0; i < dirs_count; i++) {
		free(dirs[i]);
	}
	return ret;
}

bool os_exec(utils_vector_t *args, utils_vector_t *env, const char *cwd) {
	utils_vector_typed_foreach (char *, arg, args) {
		fprintf(stderr, "%s ", *arg);
	}
	fprintf(stderr, "\n");

	fflush(NULL);
	pid_t child = fork();
	if (!child) {
		if (cwd && !os_change_cwd(cwd)) {
			exit(1);
		}
		// TODO : setup env
		string_vector_push_back(args, NULL);
		const char *command = *(char**)utils_vector_at(args, 0);
		execvp(command, args->data);
		error("%s : %s", command, strerror(errno));
		exit(1);
	}
	if (child < 0) {
		error("fork : %s", strerror(errno));
		return false;
	}

	int status;
	if (waitpid(child, &status, 0) < 0) {
		error("waitpid : %s", strerror(errno));
		return false;
	}

	if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
		return false;
	}
	return true;
}
