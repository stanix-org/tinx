#include <tinx.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <limits.h>

static void oom(void) {
	error("out of memory");
	exit(1);
}

void *xmalloc(size_t size) {
	void *ptr = malloc(size);
	if (!ptr) oom();
	return ptr;
}

void *xzalloc(size_t size) {
	void *ptr = calloc(1, size);
	if (!ptr) oom();
	return ptr;
}

char *xstrdup(const char *str) {
	char *new = strdup(str);
	if (!new) oom();
	return new;
}

char *xstrndup(const char *str, size_t n) {
	char *new = strndup(str, n);
	if (!new) oom();
	return new;
}

FILE *xfopen(const char *path, const char *mode) {
	FILE *file = fopen(path, mode);
	if (!file) {
		error("%s : %s", path, strerror(errno));
		exit(1);
	}
	return file;
}

bool file_exist(const char *path) {
	FILE *file = fopen(path, "r");
	if (file) {
		fclose(file);
		return true;
	}
	return false;
}

const char *get_basename(const char *path) {
	const char *base = strrchr(path, '/');
	if (base) {
		return base + 1;
	} else {
		return path;
	}
}

const char *get_dirname(char *buf, size_t buf_size, const char *path) {
	// a lot of this code is taken from tlibc
	
	// special case : "" should return "."
	if (!path || !strcmp(path, "")) {
		return ".";
	}

	snprintf(buf, buf_size, "%s", path);

	// remove any trailing / except if the first char is an /
	char *end = &buf[strlen(path) - 1];
	while (end > buf && *end == '/') {
		*end = '\0';
		end--;
	}

	if (!strchr(buf, '/')) {
		return ".";
	}

	// remove any trailing non slash
	strrchr(buf, '/')[1] = '\0';


	// remove any trailing /
	end = &buf[strlen(buf) - 1];
	while (end >= buf && *end == '/') {
		*end = '\0';
		end--;
	}

	if (!*buf) {
		return "/";
	} else {
		return buf;
	}
}

const char *get_realpath(char *buf, size_t buf_size, const char *path) {
	// a lot of this code is taken from tlibc

	// first let make an absolute path
	char abs_path[PATH_MAX];
	if (path[0] == '/') {
		snprintf(abs_path, sizeof(abs_path), "%s", path);
	} else {
		// relative path
		char cwd[PATH_MAX];
		if (!os_get_cwd(cwd, sizeof(cwd))) return NULL;

		// now put the two together
		snprintf(abs_path, sizeof(abs_path), "%s/%s", cwd, path);
	}

	// now create the final path without useless . .. and /

	char *dest = buf;
	char *src = abs_path;
	char last = '\0';
	while (*src) {
		if (*src == '/') {
			// "/./" are useless
			if (!strncmp(src, "/./", 3) || !strcmp(src, "/.")) {
				// skip the "/." but keep the last /
				src += 2;
				continue;
			}

			// multiple / next to each other is useless
			if (last != '/') last = *(dest++) = *src;

			// with "/../" we go back to parent
			if (!strncmp(src, "/../", 4) || !strcmp(src, "/..")) {
				// skip the "/.." but keep the last /
				src += 3;

				// if we have a / remove it
				// don't remove if it is the first / else edge case like /.. won't work
				if (dest > buf + 1 && *(dest - 1) == '/') {
					dest--;
				}

				// remove until start or /
				// NOTE : this work even on root because .. of root(nothing since we removed the /) is root(nothing)
				while (dest > buf && *(dest - 1) != '/') dest--;
				last = dest == buf ? '\0' : *(dest - 1);

				continue;
			}
			src++;
			continue;
		}
		if ((size_t)(dest - buf) >= buf_size) return NULL;
		last = *(dest++) = *(src++);
		buf_size--;
	}
	if ((size_t)(dest - buf) >= buf_size) return NULL;
	*dest = '\0';
	return buf;
}

bool download(const char *url, const char *dest) {
	return os_simple_exec(NULL, "curl", "-L", "--fail-with-body", "-o", dest, url, NULL);
}

bool can_download(const char *url) {
	// TODO : use HEAD instead ??
	return os_simple_exec(NULL, "curl", "-Lf", "-r", "0-0", "--silent", "-o", "/dev/null", url, NULL);
}

bool extract(const char *dir, const char *tar, const char *path) {
	return os_simple_exec(dir, "tar", "xf", tar, path, NULL);
}

void string_vector_init(utils_vector_t *vector) {
	utils_vector_init(vector, sizeof(char*));
}

bool string_vector_push_back(utils_vector_t *vector, char *str) {
	return utils_vector_push_back(vector, (char*[]){str}) != NULL;
}

void string_vector_destroy(utils_vector_t *vector) {
	utils_vector_typed_foreach (char *, str, vector) {
		free(*str);
	}
	utils_vector_destroy(vector);
}

bool string_vector_copy(utils_vector_t *dest, utils_vector_t *src) {
	string_vector_init(dest);
	utils_vector_typed_foreach (char *, str, src) {
		if (!string_vector_push_back(dest, xstrdup(*str))) {
			string_vector_destroy(dest);
			return false;
		}
	}
	return true;
}
