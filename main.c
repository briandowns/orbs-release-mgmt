#define _POSIX_C_SOURCE 200809L
#define _XOPEN_SOURCE 700
#define _DEFAULT_SOURCE

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <curl/curl.h>
#include <github.h>
#include <jansson.h>
#include <rattler.h>

#define STR1(x) #x
#define STR(x) STR1(x)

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

static bool
validate_format_flag(const char *format)
{
    return strcmp(format, "text") == 0 || strcmp(format, "json") == 0;
}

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
            fprintf(stderr, "error: invalid format flag value '%s'\n", format_flag);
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
            fprintf(stderr, "error: invalid created-at flag value '%s'\n", created_at_flag);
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
                    fprintf(stderr, "error: parsing JSON line %d: %s\n",
                        error.line, error.text);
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
                        fprintf(stderr, "error: parsing JSON line %d: %s\n",
                            error.line, error.text);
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

int
main(int argc, char **argv)
{
    char *token = getenv("GITHUB_TOKEN");
    if (token == NULL || token[0] == '\0') {
        fprintf(stderr, "github token not set in environment or invalid\n");
        return 1;
    }
    gh_client_init(token);

    rattler_cmd *root = rattler_new_command(STR(bin_name) " [command]",
        "Orbs release helper CLI",
        "Central command for Orbs release tasks.");
    rattler_set_version(root, STR(charts_compare_version));

    rattler_cmd *list = rattler_new_command("list [flags] <type>", "", "");
    list->cmd = list_cmd;
    rattler_set_args(list, 1, 1);
    rattler_flags_string(list, "format", 'f', "text", "text or json");
    rattler_flags_int(list, "count", 'c', 0, "number of releases to show");
    rattler_flags_string(list, "repo", 'r', "", "show releases for repo");
    rattler_flags_string(list, "created-at", 't', "", "show releases created after date (YYYY-MM-DD)");
    rattler_flags_bool(list, "latest", 'l', false, "show latest release tag");

    rattler_add_command(root, list);

    int rc = rattler_execute(root, argc, argv);

    rattler_free(root);

    return rc;
}
