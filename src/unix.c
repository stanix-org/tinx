#include <tinx.h>
#include <unistd.h>
#include <string.h>
#include <errno.h>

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
