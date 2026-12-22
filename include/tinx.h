#ifndef TINX_H
#define TINX_H

#include <libutils/vector.h>
#include <toml/toml.h>
#include <stdbool.h>
#include <stdint.h>

typedef struct source source_t;
typedef struct package package_t;
typedef struct container container_t;

typedef struct author {
	char *name;
	char *email;
} author_t;

typedef struct command {
	utils_vector_t env;
	utils_vector_t args;
	char *cwd;
} command_t;

struct source {
	char *name;
	utils_vector_t build_dependencies_names;
	utils_vector_t build_dependencies;
	utils_vector_t patches;
	utils_vector_t prepare;
	author_t author;
	char *version;
	char *revision;
	int type;
	char *dir;
	char *git;
	char *tag;
	char *commit;
	char *tar;
	char *ftp;
	char *hash;
	char *subdir;
};

#define SOURCE_DIR 1
#define SOURCE_GIT 2
#define SOURCE_TAR 3
#define SOURCE_FTP 4

struct package {
	utils_vector_t build_dependencies_names;
	utils_vector_t dependencies_names;
	utils_vector_t build_dependencies;
	utils_vector_t dependencies;
	utils_vector_t configure;
	utils_vector_t build;
	utils_vector_t install;
	author_t author;
	char *name;
	char *version;
	char *revision;
	char *description;
	char *website;
	char *source_name;
	source_t *source;
	int type;
};

typedef struct task {
	utils_vector_t dependencies_names;
	utils_vector_t dependencies;
	utils_vector_t task_dependencies;
	utils_vector_t commands;
	char *name;
} task_t;

#define PACKAGE_TOOL 1
#define PACKAGE_HOST 2

#define ACTION_FETCH      1
#define ACTION_CHECKOUT   2
#define ACTION_PATCH      3
#define ACTION_PREPARE    4

#define ACTION_CONFIGURE   6
#define ACTION_BUILD       7
#define ACTION_INSTALL     8
#define ACTION_PACKAGE     9
#define ACTION_PULL        12

#define ACTION_RUN         13

typedef struct option_def {
	char *name;
	char *default_value;
} option_def_t;

typedef struct repository {
	char *name;
	char *url;
} repository_t;

typedef struct package_manager {
	utils_vector_t dependencies_names;
	utils_vector_t dependencies;
	char *tool_name;
	utils_vector_t installed;
	utils_vector_t install;
	utils_vector_t package;
} package_manager_t;

typedef struct site {
	utils_vector_t sources;
	utils_vector_t packages;
	utils_vector_t tasks;
	utils_vector_t options;
	utils_vector_t repositories;
	utils_vector_t included_files;
	utils_vector_t imports;
	author_t author;
	package_manager_t package_manager;
	char *name;
	char *description;
	char *artifact_url;
} site_t;

typedef struct option {
	char *name;
	char *value;
} option_t;

typedef struct config {
	utils_vector_t options;
	site_t *site;
	char *build_dir;
	char *site_dir;
	char *source_dir;
	char *tool_dir;
	char *package_dir;
	char *sysroot;
	char *repository;
	const char *repository_url;
	char *artifact_url;
	char *artifact_dir;
	char *container_name;
	container_t *container;
	long parallelism;
	bool auto_pull;
} config_t;

struct container {
	const char *name;
	bool (*init)(config_t *config);
	bool (*enter)(config_t *config, utils_vector_t *args);
};

typedef struct target {
	void *data;
	int action;
	int force;
} target_t;

typedef struct target_list {
	utils_vector_t targets;
	config_t *config;
} target_list_t;

target_list_t *target_list_new(config_t *config);
void target_list_free(target_list_t *list);
bool target_list_add(target_list_t *list, void *data, int action, int force);
bool target_list_add_source(target_list_t *list, source_t *source, int action, int force);
bool target_list_add_package(target_list_t *list, package_t *package, int action, int force);
bool target_list_add_task(target_list_t *list, task_t *task, int action);

typedef struct plan_var {
	char *name;
	char *value;
} plan_var_t;

typedef struct plan_action {
	void *data;
	char *subject;
	int action;
} plan_action_t;

typedef struct plan {
	utils_vector_t actions;
	config_t *config;
} plan_t;
	
typedef struct parser_field parser_field_t;
typedef struct parser_type  parser_type_t;
typedef struct parser_table parser_table_t;

struct parser_type {
	int type;
	union {
		parser_table_t *table;
		parser_type_t *content_type;
	};
};

#define PARSER_TYPE_NULL   0
#define PARSER_TYPE_STRING 1
#define PARSER_TYPE_ARRAY  2
#define PARSER_TYPE_TABLE  3
#define PARSER_TYPE_LONG   4
#define PARSER_TYPE_BOOL   5

#define PARSER_STRING() { \
	.type = PARSER_TYPE_STRING, \
}

#define PARSER_ARRAY(...) { \
	.type = PARSER_TYPE_ARRAY, \
	.content_type = (parser_type_t[]){__VA_ARGS__}, \
}

#define PARSER_TABLE(_table) { \
	.type = PARSER_TYPE_TABLE, \
	.table = _table, \
}

#define PARSER_LONG() { \
	.type = PARSER_TYPE_LONG, \
}

#define PARSER_BOOL() { \
	.type = PARSER_TYPE_BOOL, \
}

struct parser_field {
	const char *name;
	size_t offset;
	parser_type_t type;
};

#define PARSER_FIELD(_name, _offset, ...) {.name = _name, .offset = _offset, .type = __VA_ARGS__}
#define PARSER_FIELD_STRING(name, offset) PARSER_FIELD(name, offset, PARSER_STRING())
#define PARSER_FIELD_ARRAY(name, offset, ...) PARSER_FIELD(name, offset, PARSER_ARRAY(__VA_ARGS__))
#define PARSER_FIELD_TABLE(name, offset, table) PARSER_FIELD(name, offset, PARSER_TABLE(table))
#define PARSER_FIELD_LONG(name, offset) PARSER_FIELD(name, offset, PARSER_LONG())
#define PARSER_FIELD_BOOL(name, offset) PARSER_FIELD(name, offset, PARSER_BOOL())

// an array of strings is a common thing
#define PARSER_FIELD_STRING_ARRAY(name, offset) PARSER_FIELD_ARRAY(name, offset, PARSER_STRING())

struct parser_table {
	void (*constructor)(void *ptr);
	size_t size;
	parser_field_t *fields;
};

#define PARSER_DEFINE_TABLE(constructor, size, ...) {constructor, size, .fields = (parser_field_t[]){__VA_ARGS__ {PARSER_TYPE_NULL}}}

void parser(parser_table_t *rules, void *ptr, toml_table_t *table);

site_t *site_load(const char *path);
void site_free(site_t *site);
source_t *site_get_source(site_t *site, const char *name);
package_t *site_get_package(site_t *site, const char *name);
task_t *site_get_task(site_t *site, const char *name);
option_def_t *site_get_option_def(site_t *site, const char *name);
const char *site_get_repository_url(site_t *site, const char *repository_name);

config_t *config_parse(const char *path);
void config_load(config_t *config);
config_t *config_create(const char *site_dir, const char *build_dir);
option_t *config_get_option(config_t *config, const char *name);
void config_set_site_dir(config_t *config, const char *site_dir);
void config_set_tool_dir(config_t *config, const char *tool_dir);
void config_set_sysroot(config_t *config, const char *sysroot);
void config_set_repository(config_t *config, const char *repository);
void config_set_artifact_url(config_t *config, const char *artifact_url);
void config_set_container(config_t *config, container_t *container);
void config_set_option(config_t *config, const char *name, const char *value);
void config_write(config_t *config, const char *path);
void config_free(config_t *config);
const char *config_get_container_dir(config_t *config);
const char *config_get_effective_tool_dir(config_t *config);
const char *config_get_effective_sysroot(config_t *config);
const char *config_get_source_dir(config_t *config, source_t *source, char *buf, size_t buf_size);
const char *config_get_package_build_dir(config_t *config, package_t *package, char *buf, size_t buf_size);
const char *config_get_package_tool_dir(config_t *config, package_t *package, char *buf, size_t buf_size);
const char *config_get_package_effective_tool_dir(config_t *config, package_t *package, char *buf, size_t buf_size);
const char *config_get_package_dir(config_t *config, package_t *package, char *buf, size_t buf_size);
const char *config_get_artifact_url(config_t *config);
const char *config_get_artifact_dir(config_t *config, char *buf, size_t buf_size);
const char *config_get_container_name(config_t *config);

container_t *container_get(const char *name);
bool container_init(container_t *container, config_t *config);
bool container_enter(container_t *container, config_t *config, utils_vector_t *args);

plan_t *plan_create(target_list_t *target_list);
void plan_print(plan_t *plan);
bool plan_execute(plan_t *plan);
void plan_free(plan_t *plan);

// artifacts management
bool artifact_download(config_t *config, const char *artifact_name);
bool artifact_is_cached(config_t *config, const char *artifact_name);
bool artifact_is_available(config_t *config, const char *artifact_name);
bool artifact_extract(config_t *config, const char *dir, const char *artifact_name, const char *path);
bool artifact_clear_cache(config_t *config);

// utilities
void error(const char *fmt, ...);
void warning(const char *fmt, ...);
char *xstrdup(const char *str);
char *xstrndup(const char *str, size_t n);
void *xmalloc(size_t size);
void *xzalloc(size_t size);
FILE *xfopen(const char *path, const char *mode);
bool file_exist(const char *path);
const char *get_basename(const char *path);
const char *get_dirname(char *buf, size_t buf_size, const char *path);
const char *get_realpath(char *buf, size_t buf_size, const char *path);
bool download(const char *url, const char *dest);
bool can_download(const char *url);
bool extract(const char *dir, const char *tar, const char *path);
void string_vector_init(utils_vector_t *vector);
bool string_vector_push_back(utils_vector_t *vector, char *str);
void string_vector_destroy(utils_vector_t *vector);
bool string_vector_copy(utils_vector_t *dest, utils_vector_t *src);

// crypto
typedef struct sha256_hash {
	uint32_t data[8];
} sha256_hash_t;
bool sha256_hash(FILE *file, sha256_hash_t *hash);
int sha256_hash_print(char *buf, size_t buf_size, sha256_hash_t *hash);
bool sha256_hash_check(sha256_hash_t *hash, const char *str);

// os specific stuff
bool os_touch(const char *path);
bool os_dir_exist(const char *path);
bool os_change_cwd(const char *path);
const char *os_get_cwd(char *buf, size_t buf_size);
long os_get_nproc(void);
bool os_mkdir_parents(const char *path);
bool os_mkdir(const char *path);
bool os_symlink(const char *path, const char *target);
bool os_readlink(const char *path, char *buf, size_t buf_size);
const char *os_mkdir_tmp(char *buf, size_t buf_size);
bool os_copy(const char *source, const char *dest);
bool os_rename(const char *source, const char *dest);
bool os_remove(const char *path);
bool os_exec(utils_vector_t *args, utils_vector_t *env, const char *cwd);
bool os_simple_exec(const char *cwd, const char *arg, ...);
bool os_env_set(char *var);
#endif
