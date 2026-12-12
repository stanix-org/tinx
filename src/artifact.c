#include <tinx.h>
#include <limits.h>

static const char *artifact_get_path(config_t *config, const char *artifact_name, char *buf, size_t buf_size) {
	char dir_buf[PATH_MAX];
	const char *artifact_dir = config_get_artifact_dir(config, dir_buf, sizeof(dir_buf));
	
	snprintf(buf, buf_size, "%s/%s", artifact_dir, artifact_name);
	return buf;
}

bool artifact_download(config_t *config, const char *artifact_name) {
	if (artifact_is_cached(config, artifact_name)) {
		return true;
	}

	const char *artifact_repo_url = config_get_artifact_url(config);
	if (!artifact_repo_url) {
		error("no artifact url specified");
		return false;
	}

	char dir_buf[PATH_MAX];
	const char *artifact_dir = config_get_artifact_dir(config, dir_buf, sizeof(dir_buf));
	if (!os_mkdir_parents(artifact_dir)) return false;

	char path_buf[PATH_MAX];
	const char *artifact_path = artifact_get_path(config, artifact_name, path_buf, sizeof(path_buf));

	char download_path[PATH_MAX];
	snprintf(download_path, sizeof(download_path), "%s.download", artifact_path);

	char artifact_url[PATH_MAX];
	snprintf(artifact_url, sizeof(artifact_url), "%s/%s", artifact_repo_url, artifact_name);

	if (!download(artifact_url, download_path)) {
		if (file_exist(download_path)) {
			os_remove(download_path);
		}
		return false;
	}

	if (!os_rename(download_path, artifact_path)) {
		os_remove(download_path);
		return false;
	}

	return true;
}

bool artifact_is_cached(config_t *config, const char *artifact_name) {
	char path_buf[PATH_MAX];
	const char *artifact_path = artifact_get_path(config, artifact_name, path_buf, sizeof(path_buf));
	return file_exist(artifact_path);
}

bool artifact_extract(config_t *config, const char *dir, const char *artifact_name, const char *path) {
	char path_buf[PATH_MAX];
	const char *artifact_path = artifact_get_path(config, artifact_name, path_buf, sizeof(path_buf));

	return extract(dir, artifact_path, path);
}

bool artifact_clear_cache(config_t *config) {
	char dir_buf[PATH_MAX];
	const char *artifact_dir = config_get_artifact_dir(config, dir_buf, sizeof(dir_buf));
	return os_remove(artifact_dir);
}
