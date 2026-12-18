#include <tinx.h>
#include <string.h>
#include <limits.h>

#define CONTAINER(name, init, enter) {name, init, enter}

static bool container_proot_enter(config_t *config, utils_vector_t *args) {
	char tool_binding[PATH_MAX];
	snprintf(tool_binding, sizeof(tool_binding), "%s:%s", config->tool_dir, config_get_effective_tool_dir(config));
	char sysroot_binding[PATH_MAX];
	snprintf(sysroot_binding, sizeof(sysroot_binding), "%s:%s", config->sysroot, config_get_effective_sysroot(config));
	if (!string_vector_push_back(args, xstrdup("proot"))) return false;
	if (!string_vector_push_back(args, xstrdup("-b"))) return false;
	if (!string_vector_push_back(args, xstrdup(tool_binding))) return false;
	if (!string_vector_push_back(args, xstrdup("-b"))) return false;
	if (!string_vector_push_back(args, xstrdup(sysroot_binding))) return false;
	return true;
}

static bool container_root_init(config_t *config) {
	if (!os_mkdir_parents(config_get_container_dir(config))) return false;

	const char *effective_tool_dir = config_get_effective_tool_dir(config);
	const char *real_tool_dir = config->tool_dir;
	if (file_exist(effective_tool_dir)) {
		if (!os_remove(effective_tool_dir)) return false;
	}
	if (!os_symlink(real_tool_dir, effective_tool_dir)) return false;
	
	const char *effective_sysroot = config_get_effective_sysroot(config);
	const char *real_sysroot = config->sysroot;
	if (file_exist(effective_sysroot)) {
		if (!os_remove(effective_sysroot)) return false;
	}
	if (!os_symlink(real_sysroot, effective_sysroot)) return false;
	return true;
}

static container_t containers[] = {
	CONTAINER("none",  NULL,                  NULL),
	CONTAINER("proot", NULL, container_proot_enter),
	CONTAINER("root",  container_root_init,   NULL),
	CONTAINER(NULL,    NULL,                  NULL),
};

container_t *container_get(const char *name) {
	for (size_t i = 0; containers[i].name; i++) {
		if (!strcmp(name, containers[i].name)) {
			return &containers[i];
		}
	}
	return NULL;
}

bool container_init(container_t *container, config_t *config) {
	if (!container->init) return true;
	return container->init(config);
}

bool container_enter(container_t *container, config_t *config, utils_vector_t *args) {
	if (!container->enter) return true;
	return container->enter(config, args);
}
