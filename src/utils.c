#include <tinx.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>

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

int file_exist(const char *path) {
	FILE *file = fopen(path, "r");
	if (file) {
		fclose(file);
		return 1;
	}
	return 0;
}

void change_cwd(const char *path) {
	if (chdir(path) < 0) {
		error("%s : %s", path, strerror(errno));
		exit(1);
	}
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

void string_vector_init(utils_vector_t *vector) {
	utils_vector_init(vector, sizeof(char*));
}

void string_vector_push_back(utils_vector_t *vector, char *str) {
	utils_vector_push_back(vector, (char*[]){str});
}

void string_vector_destroy(utils_vector_t *vector) {
	utils_vector_typed_foreach (char *, str, vector) {
		free(*str);
	}
	utils_vector_destroy(vector);
}

void string_vector_copy(utils_vector_t *dest, utils_vector_t *src) {
	string_vector_init(dest);
	utils_vector_typed_foreach (char *, str, src) {
		string_vector_push_back(dest, xstrdup(*str));
	}
}
