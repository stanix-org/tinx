#include <tinx.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <string.h>
#include <errno.h>
#include <dirent.h>
#include <stdarg.h>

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

bool os_mkdir(const char *path) {
	if (mkdir(path, 0777) < 0) {
		error("%s : %d", path, strerror(errno));
		return false;
	}
	return true;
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

bool os_symlink(const char *path, const char *target) {
	if (symlink(path, target) < 0) {
		error("%s : %d", path, strerror(errno));
		return false;
	}
	return true;
}

bool os_readlink(const char *path, char *buf, size_t buf_size) {
	ssize_t ret = readlink(path, buf, buf_size);
	if (ret < 0) {
		error("%s : %d", path, strerror(errno));
		return false;
	} else if ((size_t)ret >= buf_size) {
		error("%s : symlink too long", path);
		return false;
	}
	buf[ret] = '\0';
	return true;
}

const char *os_mkdir_tmp(char *buf, size_t buf_size) {
	const char *tmp = getenv("TMPDIR");
	if (!tmp) tmp = "/tmp";
	snprintf(buf, buf_size, "%s/tinx-XXXXXX", tmp);

	return mkdtemp(buf);
}

static bool copy_file(const char *source, const char *dest) {
	FILE *src = fopen(source, "r");
	if (!src) {
		error("%s : %d", source, strerror(errno));
		return false;
	}

	FILE *dst = fopen(dest, "w");
	if (!dst) {
		fclose(src);
		error("%s : %d", dest, strerror(errno));
		return false;
	}

	char buf[4096];

	size_t size = 0;
	while ((size = fread(buf, sizeof(buf), 1, src) > 0)) {
		char *ptr = buf;
		while (size > 0) {
			size_t written = fwrite(ptr, size, 1, dst);
			if (written == 0) {
				if (ferror(dst)) {
					error("%s : %d", dest, strerror(errno));
					goto error;
				} else {
					error("%s : write failed", dest);
					goto error;
				}
			}
			size -= written;
			ptr += written;
		}
	}

	if (ferror(src)) {
		error("%s : %d", source, strerror(errno));
		goto error;
	}

	fclose(src);
	fclose(dst);
	return true;

error:
	fclose(src);
	fclose(dst);
	return false;
}


static bool copy_dir(const char *source, const char *dest) {
	if (!os_mkdir_parents(dest)) return false;

	DIR *dir = opendir(source);
	if (!dir) {
		error("%s : %d", source, strerror(errno));
		return false;
	}

	struct dirent *entry;
	while ((entry = readdir(dir))) {
		if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, "..")) continue;

		char sub_source[PATH_MAX];
		snprintf(sub_source, sizeof(sub_source), "%s/%s", source, entry->d_name);

		char sub_dest[PATH_MAX];
		snprintf(sub_dest, sizeof(sub_dest), "%s/%s", dest, entry->d_name);
		if (!os_copy(sub_source, sub_dest)) {
			closedir(dir);
			return false;
		}
	}

	closedir(dir);
	return true;
}


static bool copy_symlink(const char *source, const char *dest) {
	char target[PATH_MAX];
	if (!os_readlink(source, target, sizeof(target))) return false;
	return os_symlink(dest, target);
}

bool os_copy(const char *source, const char *dest) {
	struct stat st;
	if (lstat(source, &st) < 0) {
		error("%s : %s", source, strerror(errno));
		return false;
	}

	switch (st.st_mode & S_IFMT) {
	case S_IFREG:
		return copy_file(source, dest);
	case S_IFDIR:
		return copy_dir(source, dest);
	case S_IFLNK:
		return copy_symlink(source, dest);
	default:
		error("%s : do not know how to copy", source);
		return false;
	}

	return true;
}

bool os_rename(const char *source, const char *dest) {
	if (rename(source, dest) < 0) {
		error("%s : %d", dest, strerror(errno));
		return false;
	}
	return true;
}

bool os_remove(const char *path) {
	if (remove(path) >= 0) return true;
	if (errno == ENOTEMPTY) {
		DIR *dir = opendir(path);
		if (!dir) {
			error("%s : %d", path, strerror(errno));
			return false;
		}

		struct dirent *entry;
		while ((entry = readdir(dir))) {
			if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, "..")) continue;

			char sub_path[PATH_MAX];
			snprintf(sub_path, sizeof(sub_path), "%s/%s", path, entry->d_name);
			if (!os_remove(sub_path)) {
				closedir(dir);
				return false;
			}
		}
		closedir(dir);
		if (remove(path) >= 0) return true;
	}

	error("%s : %d", path, strerror(errno));
	return false;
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
		if (env) {
			utils_vector_typed_foreach (char *, var, env) {
				if (!os_env_set(*var)) exit(1);
			}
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

bool os_simple_exec(const char *cwd, const char *arg, ...) {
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

bool os_env_set(char *var) {
	if (putenv(var) < 0) {
		error("%s : %s", var, strerror(errno));
		return false;
	}
	return true;
}
