/* Output for --status and --graph, without the workbench. */
#include "ui.h"

#include <stdio.h>
#include <string.h>

int knox_print_status_table(const char *workspace_dir, knox_options_t opts)
{
    knox_workspace_t ws;
    knox_workspace_init(&ws, workspace_dir);
    knox_discover_repos(&ws, 2);

    printf("%-28s %-14s %-10s %-10s %s\n",
           "REPOSITORY", "BRANCH", "STATE", "SYNC", "CHANGED FILES");
    printf("%-28s %-14s %-10s %-10s %s\n",
           "----------------------------", "--------------",
           "----------", "----------", "-------------");

    for (size_t i = 0; i < ws.count; i++) {
        const knox_repo_t *r = &ws.repos[i];
        char sync[32];
        if (r->ahead > 0 || r->behind > 0)
            snprintf(sync, sizeof(sync), "+%d/-%d", r->ahead, r->behind);
        else
            snprintf(sync, sizeof(sync), "synced");

        tam_str_t files = tam_str_new("");
        for (size_t c = 0; c < r->change_count && c < 5; c++) {
            if (c > 0)
                files = tam_str_cat(files, ", ");
            files = tam_str_cat(files, r->changes[c].path);
        }
        if (r->change_count > 5)
            files = tam_str_cat_printf(files, " (+%zu more)", r->change_count - 5);

        if (opts.color) {
            printf("%-28s \033[36m%-14s\033[0m %s%-10s\033[0m %-10s %s\n",
                   r->name,
                   r->branch ? r->branch : "?",
                   r->dirty ? "\033[33m" : "\033[32m",
                   r->dirty ? "dirty" : "clean",
                   sync,
                   r->dirty ? files : "-");
        } else {
            printf("%-28s %-14s %-10s %-10s %s\n",
                   r->name,
                   r->branch ? r->branch : "?",
                   r->dirty ? "dirty" : "clean",
                   sync,
                   r->dirty ? files : "-");
        }
        tam_str_free(files);
    }

    knox_workspace_free(&ws);
    return 0;
}

int knox_print_repo_graph(const char *repo_dir, size_t max_commits,
                          knox_options_t opts)
{
    knox_workspace_t ws;
    knox_workspace_init(&ws, repo_dir);
    knox_discover_repos(&ws, 1);
    if (ws.count == 0) {
        fprintf(stderr, "tam-knox: no Git repository found at %s\n", repo_dir);
        knox_workspace_free(&ws);
        return 1;
    }

    knox_graph_t g;
    knox_graph_init(&g);
    if (knox_repo_load_graph(&ws.repos[0], &g, max_commits ? max_commits : 30,
                             true, true, opts.ascii) != 0) {
        knox_graph_free(&g);
        knox_workspace_free(&ws);
        return 1;
    }

    for (size_t i = 0; i < g.commit_count; i++) {
        const knox_commit_t *c = &g.commits[i];
        char gcells[512];
        int gvis = 0;
        knox_graph_format_row(&g, i, 24, opts.color, opts.linux_vt,
                              gcells, sizeof(gcells), &gvis);
        char date_str[32];
        format_commit_date(c->timestamp, date_str, sizeof(date_str));

        printf("%s ", gcells);
        for (size_t h = 0; h < c->head_count; h++)
            printf("[%s] ", c->heads[h]);
        for (size_t rm = 0; rm < c->remote_count; rm++)
            printf("[%s] ", c->remotes[rm]);
        for (size_t t = 0; t < c->tag_count; t++)
            printf("[tag: %s] ", c->tags[t]);
        printf("%s  (%s, %s, %.8s)\n",
               c->subject ? c->subject : "",
               date_str,
               c->author ? c->author : "",
               c->hash);
    }

    knox_graph_free(&g);
    knox_workspace_free(&ws);
    return 0;
}
