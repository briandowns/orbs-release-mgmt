#define _POSIX_C_SOURCE 200809L
#define _XOPEN_SOURCE 700
#define _DEFAULT_SOURCE

#include <limits.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <curl/curl.h>
#include <git2.h>
#include <github.h>
#include <jansson.h>
#include <rattler.h>

#define STR1(x) #x
#define STR(x) STR1(x)

#define APPCO_CATALOG_URL "https://dp.apps.rancher.io/v2/_catalog"
#define CHARTS_INDEX_URL \
    "https://raw.githubusercontent.com/rancher/charts/refs/heads/%s/index.yaml"

#define RELESSE_TEMPLATE "{\"tag_name\":\"%s\"," \
        \"target_commitish\":\"%s\"," \
        \"name\":\"%s\"," \
        \"body\":\"\"," \
        \"draft\":true,\"prerelease\":false," \
        \"generate_release_notes\":false}";

typedef struct {
    const char *org;
    const char *repo;
} org_repo_entry;

static const org_repo_entry repositories[] = {
    { "rancher", "kuberlr-kubectl" },
    { "rancher", "rancher" },
    { "rancher", "charts" },
    { "rancher", "helm" },
    { "rancher", "kubectl" },
    { "rancher", "rke2" },
    { "rancher", "rke" },
    { "rancher", "k3s" },
    { "rancher", "fleet" },
    { "rancher", "turtles" },
    { "rancher", "shell" },
    { "rancher", "scc-operator" },
    { "rancher", "ob-team-charts" },
    { "rancher", "pushprox" },
    { "rancher", "ob-charts-tool" },
    { "rancher", "backup-restore-operator" },
    { "rancher", "artifact-mirror" },
    { "rancher", "ci-image" },
    { "rancherlabs", "dep-fetch" },
    { "rancherlabs", "scc-product-version-verifier" },
};

const size_t repositories_len = sizeof(repositories) / sizeof(repositories[0]);

/**
 * repo_lookup_by_org receives an org name and returns the repo name or NULL.
 */
static const char*
repo_lookup_by_org(const char *org)
{
    for (size_t i = 0; i < repositories_len; i++) {
        if (strcmp(org, repositories[i].org) == 0) {
            return repositories[i].repo;
        }
    }

    return NULL;
}

/**
 * org_lookup_by_repo receives a repo name and returns the org name or NULL.
 */
static const char*
org_lookup_by_repo(const char *repo)
{
    for (size_t i = 0; i < repositories_len; i++) {
        if (strcmp(repo, repositories[i].repo) == 0) {
            return repositories[i].org;
        }
    }

    return NULL;
}

/**
 * validate_repo receives a repo name and returns true if the repo exists.
 */
static bool
validate_repo(const char *repo)
{
    for (size_t i = 0; i < repositories_len; i++) {
        if (strcmp(repo, repositories[i].repo) == 0) {
            return true;
        }
    }

    return false;
}

/**
 * validate_format_flag receives a format string and returns true if the format
 * is valid.
 */
static bool
validate_format_flag(const char *format)
{
    return strcmp(format, "text") == 0 || strcmp(format, "json") == 0;
}

/**
 * parse_date receives a date string and a pointer to a time_t variable. It
 * parses the date string and stores the result in the time_t variable. Returns
 * 0 on success, 1 on failure.
 */
static int
parse_date(const char *s, time_t *out)
{
    struct tm tm;
    memset(&tm, 0, sizeof(tm));

    char *end;
    if (strchr(s, 'T') != NULL) {
        end = strptime(s, "%Y-%m-%dT%H:%M:%SZ", &tm);
    } else {
        end = strptime(s, "%Y%m%d", &tm);
    }

    if (end == NULL || *end != '\0') {
        return 1;
    }
    *out = timegm(&tm);

    return 0;
}

static void
list_cmd(rattler_cmd *cmd, int argc, char **argv)
{
    RATTLER_UNUSED(cmd);
    RATTLER_UNUSED(argc);

    const char *type = argv[0];
    const char *format_flag = rattler_flag_string(cmd, "format");
    if (format_flag == NULL || format_flag[0] == '\0') {
        format_flag = "text";

        if (!validate_format_flag(format_flag)) {
            printf("error: invalid format flag value '%s'\n", format_flag);
            return;
        }
    }

    int count_flag = rattler_flag_int(cmd, "count");
    int count = 0;
    if (count_flag > 0) {
        count = count_flag;
    }
    size_t current_count = count;

    const char *repo_flag = rattler_flag_string(cmd, "repo");

    const char *created_at_flag = rattler_flag_string(cmd, "created-at");
    time_t created_at = 0;
    if (created_at_flag != NULL && created_at_flag[0] != '\0') {
        if (parse_date(created_at_flag, &created_at) != 0) {
            printf("error: invalid created-at flag value '%s'\n",
                created_at_flag);
            return;
        }
    }

    const bool latest_flag = rattler_flag_bool(cmd, "latest");

    json_error_t error;

    gh_client_response_t *res = NULL;

    if (strcmp(type, "releases") == 0) {
        for (size_t i = 0; i < repositories_len; i++) {
            if (strcmp(repo_flag, "") != 0 && 
                strcmp(repo_flag, repositories[i].repo) != 0) {
                continue;
            }

            printf("%s/%s:\n", repositories[i].org, repositories[i].repo);

            if (latest_flag) {
                res = gh_client_repo_releases_latest(
                    repositories[i].org, repositories[i].repo);
                if (res->err_msg != NULL) {
                    printf("error: %s\n", res->err_msg);
                    return;
                }

                json_t *root = json_loads(res->resp, 0, &error);
                if (root == NULL) {
                    printf("error: parsing JSON line %d: %s\n", error.line,
                        error.text);
                    gh_client_response_free(res);
                    return;
                }

                json_t *tag_name = json_object_get(root, "tag_name");
                const char *tag = json_string_value(tag_name);

                printf("    %s\n", tag);
            } else {
                res = gh_client_repo_releases_list(
                repositories[i].org, repositories[i].repo, NULL);
                if (res->err_msg != NULL) {
                    printf("error: %s\n", res->err_msg);
                    return;
                }

                if (res->resp != NULL) {
                    json_t *root = json_loads(res->resp, 0, &error);
                    if (root == NULL) {
                        printf("error: parsing JSON line %d: %s\n", error.line,
                            error.text);
                        gh_client_response_free(res);
                        return;
                    }

                    if (json_is_array(root)) {
                        size_t index;
                        json_t *value;

                        json_array_foreach(root, index, value) {
                            if (json_is_object(value)) {
                                json_t *tag_name = json_object_get(value, "tag_name");
                                const char *tag = json_string_value(tag_name);

                                json_t *created_at_ts = json_object_get(value, "created_at");
                                const char *tag_created_at = json_string_value(created_at_ts);

                                if (created_at != 0) {
                                    time_t tag_time = 0;

                                    if (parse_date(tag_created_at, &tag_time) != 0) {
                                        printf("error: invalid created-at from GH API '%s'\n",
                                            tag_created_at);
                                        gh_client_response_free(res);
                                        json_decref(root);
                                        return;
                                    }

                                    if (tag_time >= created_at) {
                                        printf("    %s  %s\n", tag_created_at, tag);
                                    }
                                } else {
                                    printf("    %s\n", tag);
                                }
                            }
                            current_count--;
                            if (current_count == 0) {
                                current_count = count;
                                break;
                            }
                        }
                    }

                    json_decref(root);
                }
            }
        }

        if (res != NULL) {
            gh_client_response_free(res);
        }
    }

    return;
}

static void
tag_cmd(rattler_cmd *cmd, int argc, char **argv)
{
    RATTLER_UNUSED(cmd);
    RATTLER_UNUSED(argc);

    const char *repo_name = argv[0];
    if (!validate_repo(repo_name)) {
        printf("error: invalid repo '%s'\n", repo_name);
        return;
    }

    const char *org = org_lookup_by_repo(repo_name);
    if (org == NULL) {
        printf("error: could not find org for repo '%s'\n", repo_name);
        return;
    }

    const char *tag_name = argv[1];

    const char *path_flag = rattler_flag_string(cmd, "path");
    const bool dry_run_flag = rattler_flag_bool(cmd, "dry-run");

    if (dry_run_flag) {
        printf("dry-run: would create tag '%s' for repo '%s/%s'\n",
            tag_name, org, repo_name);
        git_libgit2_shutdown();
        return;
    }

    git_libgit2_init();

    git_repository *repo = NULL;
    char repo_path[PATH_MAX];
    snprintf(repo_path, PATH_MAX, "%s/%s", path_flag, repo_name);
    if (git_repository_open(&repo, repo_path) != 0) {
        printf("error: failed to open repository\n");
        git_libgit2_shutdown();
        return;
    }

    git_object *target_commit = NULL;
    if (git_revparse_single(&target_commit, repo, "HEAD") != 0) {
        printf("error: failed to resolve HEAD commit\n");
        git_repository_free(repo);
        git_libgit2_shutdown();
        return;
    }

	git_config *config = NULL;
	git_config *global = NULL;
	git_buf name_buf = GIT_BUF_INIT;
	git_buf email_buf = GIT_BUF_INIT;

	int rc = git_config_open_default(&config);
	if (rc != 0) {
		printf("error: git_config_open_default\n");
		goto cleanup;
	}

	rc = git_config_open_level(&global, config, GIT_CONFIG_LEVEL_GLOBAL);
	if (rc != 0) {
		printf("error: git_config_open_level\n");
		goto cleanup;
	}

	rc = git_config_get_string_buf(&name_buf, global, "user.name");
	if (rc == GIT_ENOTFOUND) {
		printf("error: user.name not found\n");
        goto cleanup;
	} else {
		printf("error: failed to get user.name\n");
        goto cleanup;
	} 

	git_buf_dispose(&name_buf);

	rc = git_config_get_string_buf(&email_buf, global, "user.email");
	if (rc == GIT_ENOTFOUND) {
		printf("error: user.email not found\n");
        goto cleanup;
	} else {
		printf("error: failed to get user.email\n");
        goto cleanup;
	}

    git_signature *tagger = NULL;
    rc = git_signature_now(&tagger, name_buf.ptr, email_buf.ptr);
    if (rc != 0) {
        printf("error: failed to create signature\n");
        goto cleanup;
    }

    git_oid tag_oid;
    // rc = git_tag_create(&tag_oid,repo, tag_name, target_commit, tagger, tag_name, 0);
    // if (rc != 0) {
    //     printf("error: failed to create tag\n");
    //     goto cleanup;
    // }

    git_signature_free(tagger);

cleanup:
    git_buf_dispose(&name_buf);
	git_buf_dispose(&email_buf);
	git_config_free(global);
	git_config_free(config);
    git_repository_free(repo);
	git_libgit2_shutdown();
    
}

int
main(int argc, char **argv)
{
    char *token = getenv("GITHUB_TOKEN");
    if (token == NULL || token[0] == '\0') {
        printf("error: github token not set in environment or invalid\n");
        return 1;
    }
    gh_client_init(token);

    rattler_cmd *root = rattler_new_command(STR(bin_name) " [command]",
        "Orbs release helper CLI",
        "Central command for Orbs release tasks.");
    rattler_set_version(root, STR(charts_compare_version));

    rattler_cmd *list = rattler_new_command("list [flags] <type>", "",
        "List Orbs release related information. Type can be 'releases'\n");
    list->cmd = list_cmd;
    rattler_set_args(list, 1, 1);
    rattler_flags_string(list, "format", 'f', "text", "text or json");
    rattler_flags_int(list, "count", 'c', 0, "number of releases to show");
    rattler_flags_string(list, "repo", 'r', "", "show releases for repo");
    rattler_flags_string(list, "created-at", 't', "", "show releases created after date (YYYY-MM-DD)");
    rattler_flags_bool(list, "latest", 'l', false, "show latest release tag");

    rattler_cmd *tag = rattler_new_command("tag [flags] <repo>", "", "");
    tag->cmd = tag_cmd;
    rattler_set_args(tag, 2, 2);
    rattler_flags_string(tag, "path", 'p', ".", "path to the git repository");
    rattler_flags_bool(tag, "dry-run", 'd', false, "perform a dry run without creating a tag");

    rattler_add_command(root, list);
    rattler_add_command(root, tag);

    int rc = rattler_execute(root, argc, argv);

    rattler_free(root);

    return rc;
}
