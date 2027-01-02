// The ZIP writer without its LZMA option, which would pull in the whole LZMA encoder.
#include "config.h"
#undef HAVE_LZMA_H
#undef HAVE_LIBLZMA
#undef HAVE_BZLIB_H
#undef HAVE_LIBBZ2
// Squashing is shared out between the cores.
#include "../../many.h"
#undef deflateInit2
#define deflateInit2(s, level, method, bits, mem, how) many_start(s, level)
#define deflate(s, flush) many_deflate(s, flush)
#define deflateEnd(s) many_end(s)
#include "archive_write_set_format_zip.inc"

// From archive_write_set_format.c, which would otherwise pull in every other writer.
void
__archive_write_entry_filetype_unsupported(struct archive *a,
    struct archive_entry *entry, const char *format)
{
	const char *name = NULL;

	switch (archive_entry_filetype(entry)) {
	/*
	 * All formats should be able to archive regular files (AE_IFREG)
	 */
	case AE_IFDIR:
		name = "directories";
		break;
	case AE_IFLNK:
		name = "symbolic links";
		break;
	case AE_IFCHR:
		name = "character devices";
		break;
	case AE_IFBLK:
		name = "block devices";
		break;
	case AE_IFIFO:
		name = "named pipes";
		break;
	case AE_IFSOCK:
		name = "sockets";
		break;
	default:
		break;
	}

	if (name != NULL) {
		archive_set_error(a, ARCHIVE_ERRNO_FILE_FORMAT,
		    "%s: %s format cannot archive %s",
		    archive_entry_pathname(entry), format, name);
	} else {
		archive_set_error(a, ARCHIVE_ERRNO_FILE_FORMAT,
		    "%s: %s format cannot archive files with mode 0%lo",
		    archive_entry_pathname(entry), format,
		    (unsigned long)archive_entry_mode(entry));
	}
}
