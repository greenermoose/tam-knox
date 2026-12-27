/* Remove a test's own folder. mkdtemp made it directly under /tmp, and
 * tam_fs_remove_tree takes a bare name, never a path. */
#ifndef SCRATCH_H
#define SCRATCH_H

#include <tam.h>

#include <assert.h>
#include <fcntl.h>
#include <string.h>
#include <unistd.h>

static inline void remove_scratch(const char *dir)
{
	assert(strncmp(dir, "/tmp/", 5) == 0);
	int tmp = open("/tmp", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
	assert(tmp >= 0);
	assert(tam_fs_remove_tree(tmp, dir + 5) == 0);
	close(tmp);
}

#endif
