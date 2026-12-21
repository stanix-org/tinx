#include <toml/toml.h>
#include <tinx.h>
#include <stdlib.h>
#include <limits.h>

static void command_constructor(void *ptr) {
	command_t *command = ptr;
	string_vector_init(&command->args);
	string_vector_init(&command->env);
}

static void source_constructor(void *ptr) {
	source_t *source = ptr;
	string_vector_init(&source->build_dependencies_names);
	utils_vector_init(&source->build_dependencies, sizeof(package_t*));
	utils_vector_init(&source->prepare, sizeof(command_t));
	string_vector_init(&source->patches);
}

static void package_constructor(void *ptr) {
	package_t *package = ptr;
	package->type = PACKAGE_HOST;
	string_vector_init(&package->build_dependencies_names);
	string_vector_init(&package->dependencies_names);
	utils_vector_init(&package->build_dependencies, sizeof(package_t*));
	utils_vector_init(&package->dependencies, sizeof(package_t*));
	utils_vector_init(&package->configure, sizeof(command_t));
	utils_vector_init(&package->build, sizeof(command_t));
	utils_vector_init(&package->install, sizeof(command_t));
}

static void tool_constructor(void *ptr) {
	package_t *package = ptr;
	package->type = PACKAGE_TOOL;
	string_vector_init(&package->build_dependencies_names);
	string_vector_init(&package->dependencies_names);
	utils_vector_init(&package->build_dependencies, sizeof(package_t*));
	utils_vector_init(&package->dependencies, sizeof(package_t*));
	utils_vector_init(&package->configure, sizeof(command_t));
	utils_vector_init(&package->build, sizeof(command_t));
	utils_vector_init(&package->install, sizeof(command_t));
}

static void task_constructor(void *ptr) {
	task_t *task = ptr;
	string_vector_init(&task->dependencies_names);
	utils_vector_init(&task->dependencies, sizeof(package_t*));
	utils_vector_init(&task->task_dependencies, sizeof(task_t*));
	utils_vector_init(&task->commands, sizeof(command_t));
}

static parser_table_t author_table = PARSER_DEFINE_TABLE(
	NULL,
	sizeof(author_t),
	PARSER_FIELD_STRING("name",  offsetof(author_t, name)),
	PARSER_FIELD_STRING("email", offsetof(author_t, email)),
);

static parser_table_t command_table = PARSER_DEFINE_TABLE(
	command_constructor,
	sizeof(command_t),
	PARSER_FIELD_STRING_ARRAY("args", offsetof(command_t, args)),
	PARSER_FIELD_STRING_ARRAY("env",  offsetof(command_t, env)),
	PARSER_FIELD_STRING("cwd",        offsetof(command_t, cwd)),
);

static parser_table_t source_table = PARSER_DEFINE_TABLE(
	source_constructor,
	sizeof(source_t),
	PARSER_FIELD_STRING("name",          offsetof(source_t, name)),
	PARSER_FIELD_TABLE("author",         offsetof(site_t, author), &author_table),
	PARSER_FIELD_STRING("version",       offsetof(source_t, version)),
	PARSER_FIELD_STRING("revision",      offsetof(source_t, revision)),
	PARSER_FIELD_STRING("directory",     offsetof(source_t, dir)),
	PARSER_FIELD_STRING("dir",           offsetof(source_t, dir)),
	PARSER_FIELD_STRING("git",           offsetof(source_t, git)),
	PARSER_FIELD_STRING("tag",           offsetof(source_t, tag)),
	PARSER_FIELD_STRING("commit",        offsetof(source_t, commit)),
	PARSER_FIELD_STRING("tar",           offsetof(source_t, tar)),
	PARSER_FIELD_STRING("ftp",           offsetof(source_t, ftp)),
	PARSER_FIELD_STRING("hash",          offsetof(source_t, hash)),
	PARSER_FIELD_STRING("subdir",        offsetof(source_t, subdir)),
	PARSER_FIELD_ARRAY("prepare",        offsetof(source_t, prepare), PARSER_TABLE(&command_table)),
	PARSER_FIELD_STRING_ARRAY("patches", offsetof(source_t, patches)),
	PARSER_FIELD_STRING_ARRAY("build_dependencies", offsetof(source_t, build_dependencies_names)),
);

static parser_table_t package_table = PARSER_DEFINE_TABLE(
	package_constructor,
	sizeof(package_t),
	PARSER_FIELD_STRING("name",            offsetof(package_t, name)),
	PARSER_FIELD_STRING("source",          offsetof(package_t, source_name)),
	PARSER_FIELD_TABLE("author",           offsetof(site_t, author), &author_table),
	PARSER_FIELD_STRING("version",         offsetof(package_t, version)),
	PARSER_FIELD_STRING("revision",        offsetof(package_t, revision)),
	PARSER_FIELD_STRING("description",     offsetof(package_t, description)),
	PARSER_FIELD_STRING("website",         offsetof(package_t, website)),
	PARSER_FIELD_ARRAY("configure",        offsetof(package_t, configure), PARSER_TABLE(&command_table)),
	PARSER_FIELD_ARRAY("build",            offsetof(package_t, build), PARSER_TABLE(&command_table)),
	PARSER_FIELD_ARRAY("install",          offsetof(package_t, install), PARSER_TABLE(&command_table)),
	PARSER_FIELD_STRING_ARRAY("build_dependencies", offsetof(package_t, build_dependencies_names)),
	PARSER_FIELD_STRING_ARRAY("dependencies",       offsetof(package_t,	dependencies_names)),
);

static parser_table_t tool_table = PARSER_DEFINE_TABLE(
	tool_constructor,
	sizeof(package_t),
	PARSER_FIELD_STRING("name",            offsetof(package_t, name)),
	PARSER_FIELD_STRING("source",          offsetof(package_t, source_name)),
	PARSER_FIELD_TABLE("author",           offsetof(site_t, author), &author_table),
	PARSER_FIELD_STRING("version",         offsetof(package_t, version)),
	PARSER_FIELD_STRING("revision",        offsetof(package_t, revision)),
	PARSER_FIELD_STRING("description",     offsetof(package_t, description)),
	PARSER_FIELD_STRING("website",         offsetof(package_t, website)),
	PARSER_FIELD_ARRAY("configure",        offsetof(package_t, configure), PARSER_TABLE(&command_table)),
	PARSER_FIELD_ARRAY("build",            offsetof(package_t, build), PARSER_TABLE(&command_table)),
	PARSER_FIELD_ARRAY("install",          offsetof(package_t, install), PARSER_TABLE(&command_table)),
	PARSER_FIELD_STRING_ARRAY("build_dependencies", offsetof(package_t, build_dependencies_names)),
	PARSER_FIELD_STRING_ARRAY("dependencies",       offsetof(package_t,	dependencies_names)),
);

static parser_table_t task_table = PARSER_DEFINE_TABLE(
	task_constructor,
	sizeof(task_t),
	PARSER_FIELD_STRING("name",               offsetof(task_t, name)),
	PARSER_FIELD_ARRAY("commands",            offsetof(task_t, commands), PARSER_TABLE(&command_table)),
	PARSER_FIELD_STRING_ARRAY("dependencies", offsetof(task_t, dependencies_names)),
);

static parser_table_t option_def_table = PARSER_DEFINE_TABLE(
	NULL,
	sizeof(option_def_t),
	PARSER_FIELD_STRING("name",    offsetof(option_def_t, name)),
	PARSER_FIELD_STRING("default", offsetof(option_def_t, default_value)),
);

static parser_table_t repository_table = PARSER_DEFINE_TABLE(
	NULL,
	sizeof(repository_t),
	PARSER_FIELD_STRING("name", offsetof(repository_t, name)),
	PARSER_FIELD_STRING("url",  offsetof(repository_t, url)),
);

static parser_table_t package_manager_table = PARSER_DEFINE_TABLE(
	NULL,
	sizeof(package_manager_t),
	PARSER_FIELD_ARRAY("install",   offsetof(package_manager_t, install), PARSER_TABLE(&command_table)),
	PARSER_FIELD_ARRAY("installed", offsetof(package_manager_t, installed), PARSER_TABLE(&command_table)),
	PARSER_FIELD_ARRAY("package",   offsetof(package_manager_t, package), PARSER_TABLE(&command_table)),
	PARSER_FIELD_STRING_ARRAY("dependencies", offsetof(package_manager_t, dependencies_names)),
);

static parser_table_t site_desc_table = PARSER_DEFINE_TABLE(
	NULL,
	sizeof(site_t),
	PARSER_FIELD_STRING("name",            offsetof(site_t, name)),
	PARSER_FIELD_STRING("description",     offsetof(site_t, description)),
	PARSER_FIELD_STRING("artifact_url",    offsetof(site_t, artifact_url)),
	PARSER_FIELD_ARRAY("options",          offsetof(site_t, options),      PARSER_TABLE(&option_def_table)),
	PARSER_FIELD_ARRAY("repositories",     offsetof(site_t, repositories), PARSER_TABLE(&repository_table)),
	PARSER_FIELD_TABLE("author",           offsetof(site_t, author),       &author_table),
	PARSER_FIELD_STRING_ARRAY("imports",   offsetof(site_t, imports)),
);

static parser_table_t site_table = PARSER_DEFINE_TABLE(
	NULL,
	sizeof(site_t),
	PARSER_FIELD_TABLE("site",            0 /* the wole table itself*/,      &site_desc_table),
	PARSER_FIELD_TABLE("package_manager", offsetof(site_t, package_manager), &package_manager_table),
	PARSER_FIELD_ARRAY("sources",         offsetof(site_t, sources),       PARSER_TABLE(&source_table)),
	PARSER_FIELD_ARRAY("packages",        offsetof(site_t, packages),      PARSER_TABLE(&package_table)),
	PARSER_FIELD_ARRAY("tools",           offsetof(site_t, packages),      PARSER_TABLE(&tool_table)),
	PARSER_FIELD_ARRAY("tasks",           offsetof(site_t, tasks),         PARSER_TABLE(&task_table)),
);

static void site_load_file(site_t *site, const char *path) {
	// prevent double inclusion
	utils_vector_typed_foreach (char *, included, &site->included_files) {
		if (!strcmp(path, *included)) {
			error("cannot include twice '%s'", path);
			exit(1);
		}
	}
	string_vector_push_back(&site->included_files, xstrdup(path));

	toml_error_t toml_error;
	toml_table_t *table = toml_parse_file(path, &toml_error);
	if (!table) {
		char buf[256];
		toml_error_to_str(&toml_error, buf, sizeof(buf));
		error("%s", buf);
		toml_error_free(&toml_error);
		exit(1);
	}

	parser(&site_table, site, table);
	toml_table_free(table);

	utils_vector_t imports;
	string_vector_init(&imports);
	utils_vector_typed_foreach (char *, import, &site->imports) {
		// we steal the ref from site->imports
		utils_vector_push_back(&imports, import);
	}
	utils_vector_clear(&site->imports);
		

	utils_vector_typed_foreach (char *, import, &imports) {
		const char *import_path = *import;
		// relative paths are relative to the directory of the current file
		if (import_path[0] == '/') {
			site_load_file(site, import_path);
		} else {
			const char *dir_end = strrchr(path, '/');
			if (dir_end) {
				char full_path[PATH_MAX];
				snprintf(full_path, sizeof(full_path), "%.*s/%s", (int)(dir_end - path), path, import_path);
				site_load_file(site, full_path);
			} else {
				site_load_file(site, import_path);
			}
		}
	}
	string_vector_destroy(&imports);
}

static int site_check_source(site_t *site, source_t *source) {
	if (!source->name) {
		error("sources must have a name");
		return -1;
	}

	if (source->dir) {
		source->type = SOURCE_DIR;
	} else if (source->git) {
		source->type = SOURCE_GIT;
	} else if (source->tar) {
		source->type = SOURCE_TAR;
	} else if (source->ftp) {
		source->type = SOURCE_FTP;
	} else {
		error("source '%s' has neither directory nor git nor tar nor ftp specified", source->name);
		return -1;
	}

	int ret = 0;
	switch (source->type) {
	case SOURCE_GIT:
		if (!source->commit && !source->tag) {
			error("neither commit nor tag specified for source '%s'", source->name);
			ret = -1;
		}
		break;
	case SOURCE_TAR:
	case SOURCE_FTP:
		if (!source->hash) {
			warning("no hash specified for source '%s'", source->name);
		}
		break;
	}

	utils_vector_typed_foreach (char *, build_dependency_name, &source->build_dependencies_names) {
		package_t *build_dependency = site_get_package(site, *build_dependency_name);
		if (!build_dependency) {
			error("unknown package '%s' as build dependency for source '%s'", *build_dependency_name, source->name);
			ret = -1;
			continue;
		}
		utils_vector_push_back(&source->build_dependencies, &build_dependency);
	}
	return ret;
}

static int site_check_package(site_t *site, package_t *package) {
	if (!package->name) {
		error("packages must have a name");
		return -1;
	}

	int ret = 0;

	utils_vector_typed_foreach (char *, build_dependency_name, &package->build_dependencies_names) {
		package_t *build_dependency = site_get_package(site, *build_dependency_name);
		if (!build_dependency) {
			error("unknown package '%s' as build dependency for package '%s'", *build_dependency_name, package->name);
			ret = -1;
			continue;
		}
		utils_vector_push_back(&package->build_dependencies, &build_dependency);
	}

	utils_vector_typed_foreach (char *, dependency_name, &package->dependencies_names) {
		package_t *dependency = site_get_package(site, *dependency_name);
		if (!dependency) {
			error("unknown package '%s' as dependency for package '%s'", *dependency_name, package->name);
			ret = -1;
			continue;
		}
		utils_vector_push_back(&package->dependencies, &dependency);
	}

	if (package->source_name) {
		source_t *source = site_get_source(site, package->source_name);
		if (!source) {
			error("unknown source '%s' for package '%s'", package->source_name, package->name);
			ret = -1;
		} else {
			package->source = source;
		}
	}
	return ret;
}

static int site_check_task(site_t *site, task_t *task) {
	if (!task->name) {
		error("tasks must have a name");
		return -1;
	}

	int ret = 0;
	
	utils_vector_typed_foreach (char *, dependency_name, &task->dependencies_names) {
		package_t *dependency = site_get_package(site, *dependency_name);
		if (dependency) {
			utils_vector_push_back(&task->dependencies, &dependency);
			continue;
		}
		task_t *task_dependency = site_get_task(site, *dependency_name);
		if (task_dependency) {
			utils_vector_push_back(&task->task_dependencies, &task_dependency);
			continue;
		}
		error("unknown package or task '%s' as dependency for task '%s'", *dependency_name, task->name);
		ret = -1;
		continue;
	}
	return ret;
}

static int site_check_package_manager(site_t *site, package_manager_t *package_manager) {
	int ret = 0;
	utils_vector_typed_foreach (char *, dependency_name, &package_manager->dependencies_names) {
		package_t *dependency = site_get_package(site, *dependency_name);
		if (!dependency) {
			error("unknown package '%s' as dependency for package manager", *dependency_name);
			ret = -1;
			continue;
		}
		utils_vector_push_back(&package_manager->dependencies, &dependency);
	}
	return ret;
}

static int package_manager_init(package_manager_t *package_manager) {
	utils_vector_init(&package_manager->installed, sizeof(command_t));
	utils_vector_init(&package_manager->install,   sizeof(command_t));
	utils_vector_init(&package_manager->package,   sizeof(command_t));
	utils_vector_init(&package_manager->dependencies, sizeof(package_t*));
	string_vector_init(&package_manager->dependencies_names);
	return 0;
}

site_t *site_load(const char *path) {
	site_t *site = xzalloc(sizeof(site_t));

	utils_vector_init(&site->sources,       sizeof(source_t));
	utils_vector_init(&site->packages,      sizeof(package_t));
	utils_vector_init(&site->tasks,         sizeof(task_t));
	utils_vector_init(&site->options,       sizeof(option_def_t));
	utils_vector_init(&site->repositories,  sizeof(repository_t));
	string_vector_init(&site->imports);
	string_vector_init(&site->included_files);
	package_manager_init(&site->package_manager);
	
	site_load_file(site, path);

	int ret = 0;
	utils_vector_typed_foreach (source_t, source, &site->sources) {
		if (site_check_source(site, source) < 0) ret = -1;
	}
	utils_vector_typed_foreach (package_t, package, &site->packages) {
		if (site_check_package(site, package) < 0) ret = -1;
	}
	utils_vector_typed_foreach (task_t, task, &site->tasks) {
		if (site_check_task(site, task) < 0) ret = -1;
	}

	if (site_check_package_manager(site, &site->package_manager) < 0) ret = -1;

	if (ret == -1) exit(1);

	return site;
}

static void author_destroy(author_t *author) {
	free(author->name);
	free(author->email);
}

static void command_destroy(command_t *command) {
	string_vector_destroy(&command->args);
	string_vector_destroy(&command->env);
	free(command->cwd);
}

static void source_destroy(source_t *source) {
	string_vector_destroy(&source->build_dependencies_names);
	utils_vector_destroy(&source->build_dependencies);
	string_vector_destroy(&source->patches);
	utils_vector_typed_foreach (command_t, command, &source->prepare) {
		command_destroy(command);
	}
	utils_vector_destroy(&source->prepare);
	author_destroy(&source->author);
	free(source->version);
	free(source->revision);
	free(source->dir);
	free(source->git);
	free(source->tag);
	free(source->commit);
	free(source->tar);
	free(source->ftp);
	free(source->hash);
}

static void package_destroy(package_t *package) {
	string_vector_destroy(&package->build_dependencies_names);
	string_vector_destroy(&package->dependencies_names);
	utils_vector_destroy(&package->build_dependencies);
	utils_vector_destroy(&package->dependencies);
	utils_vector_typed_foreach (command_t, command, &package->configure) {
		command_destroy(command);
	}
	utils_vector_destroy(&package->configure);
	utils_vector_typed_foreach (command_t, command, &package->build) {
		command_destroy(command);
	}
	utils_vector_destroy(&package->build);
	utils_vector_typed_foreach (command_t, command, &package->install) {
		command_destroy(command);
	}
	utils_vector_destroy(&package->install);
	author_destroy(&package->author);
	free(package->name);
	free(package->version);
	free(package->revision);
	free(package->description);
	free(package->source_name);
}

static void task_destroy(task_t *task) {
	string_vector_destroy(&task->dependencies_names);
	utils_vector_destroy(&task->dependencies);
	utils_vector_destroy(&task->task_dependencies);
	utils_vector_typed_foreach (command_t, command, &task->commands) {
		command_destroy(command);
	}
	utils_vector_destroy(&task->commands);
	free(task->name);
}

static void package_manager_destroy(package_manager_t *package_manager) {
	utils_vector_typed_foreach (command_t, command, &package_manager->installed) {
		command_destroy(command);
	}
	utils_vector_destroy(&package_manager->installed);
	utils_vector_typed_foreach (command_t, command, &package_manager->install) {
		command_destroy(command);
	}
	utils_vector_destroy(&package_manager->install);
	utils_vector_typed_foreach (command_t, command, &package_manager->package) {
		command_destroy(command);
	}
	utils_vector_destroy(&package_manager->package);
	utils_vector_destroy(&package_manager->dependencies);
	string_vector_destroy(&package_manager->dependencies_names);
}

static void option_def_destroy(option_def_t *option_def) {
	free(option_def->name);
	free(option_def->default_value);
}

static void repository_destroy(repository_t *repository) {
	free(repository->name);
	free(repository->url);
}

void site_free(site_t *site) {
	utils_vector_typed_foreach (source_t, source, &site->sources) {
		source_destroy(source);
	}
	utils_vector_typed_foreach (package_t, package, &site->packages) {
		package_destroy(package);
	}
	utils_vector_typed_foreach (task_t, task, &site->tasks) {
		task_destroy(task);
	}
	utils_vector_typed_foreach (option_def_t, option_def, &site->options) {
		option_def_destroy(option_def);
	}
	utils_vector_typed_foreach (repository_t, repository, &site->repositories) {
		repository_destroy(repository);
	}
	author_destroy(&site->author);
	package_manager_destroy(&site->package_manager);
	utils_vector_destroy(&site->sources);
	utils_vector_destroy(&site->packages);
	utils_vector_destroy(&site->tasks);
	utils_vector_destroy(&site->options);
	utils_vector_destroy(&site->repositories);
	string_vector_destroy(&site->imports);
	string_vector_destroy(&site->included_files);
	free(site);
}

source_t *site_get_source(site_t *site, const char *name) {
	utils_vector_typed_foreach (source_t, source, &site->sources) {
		if (!strcmp(source->name, name)) {
			return source;
		}
	}
	return NULL;
}

package_t *site_get_package(site_t *site, const char *name) {
	utils_vector_typed_foreach (package_t, package, &site->packages) {
		if (!strcmp(package->name, name)) {
			return package;
		}
	}
	return NULL;
}

task_t *site_get_task(site_t *site, const char *name) {
	utils_vector_typed_foreach (task_t, task, &site->tasks) {
		if (!strcmp(task->name, name)) {
			return task;
		}
	}
	return NULL;
}

option_def_t *site_get_option_def(site_t *site, const char *name) {
	utils_vector_typed_foreach (option_def_t, option_def, &site->options) {
		if (!strcmp(option_def->name, name)) {
			return option_def;
		}
	}
	return NULL;
}

const char *site_get_repository_url(site_t *site, const char *repository_name) {
	// maybee it's direcly an url
	if (strchr(repository_name, '/')) return repository_name;

	utils_vector_typed_foreach (repository_t, repository, &site->repositories) {
		if (!strcmp(repository->name, repository_name)) {
			return repository->url;
		}
	}
	return NULL;
}
