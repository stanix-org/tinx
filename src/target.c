#include <tinx.h>

target_list_t *target_list_new(config_t *config) {
	target_list_t *list = xzalloc(sizeof(target_list_t));
	if (!list) return NULL;
	utils_vector_init(&list->targets, sizeof(target_t));
	list->config = config;
	return list;
}

void target_list_free(target_list_t *list) {
	utils_vector_destroy(&list->targets);
}

bool target_list_add(target_list_t *list, void *data, int action, int force) {
	target_t target = {
		.data   = data,
		.action = action,
		.force  = force,
	};
	return utils_vector_push_back(&list->targets, &target) != NULL;
}

bool target_list_add_package(target_list_t *list, package_t *package, int action, int force) {
	return target_list_add(list, package, action, force);
}

bool target_list_add_source(target_list_t *list, source_t *source, int action, int force) {
	return target_list_add(list, source, action, force);
}

bool target_list_add_task(target_list_t *list, task_t *task, int action) {
	return target_list_add(list, task, action, 0);
}
