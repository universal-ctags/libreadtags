/*
*   Copyright (c) 2026, Masatake YAMATO
*
*   This source code is released into the public domain.
*
*   Testing binary search with long tag lines and edge cases (issue #59).
*/

#include "readtags.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define TMP_TAGS "./remove-me-long-tag-line.tags"

static int
compare_search (const char *path, const char *key, int opts, tagSortType sort_type)
{
	tagFileInfo info_bin, info_seq;
	tagFile *f_bin = tagsOpen (path, &info_bin);
	tagFile *f_seq = tagsOpen (path, &info_seq);

	if (f_bin == NULL || !info_bin.status.opened ||
		f_seq == NULL || !info_seq.status.opened)
	{
		fprintf (stderr, "failed to open %s\n", path);
		if (f_bin) tagsClose (f_bin);
		if (f_seq) tagsClose (f_seq);
		return 1;
	}

	tagsSetSortType (f_bin, sort_type);
	tagsSetSortType (f_seq, TAG_UNSORTED);

	tagEntry e_bin, e_seq;
	tagResult r_bin = tagsFind (f_bin, &e_bin, key, opts);
	tagResult r_seq = tagsFind (f_seq, &e_seq, key, opts);

	int step = 0;
	int failed = 0;
	while (1)
	{
		if (r_bin != r_seq || tagsGetErrno (f_bin) != tagsGetErrno (f_seq))
		{
			fprintf (stderr,
					 "mismatch on %s key=<%s> opts=%d sort=%d step=%d: "
					 "bin=%d(err=%d) seq=%d(err=%d)\n",
					 path, key, opts, (int) sort_type, step,
					 (int) r_bin, tagsGetErrno (f_bin),
					 (int) r_seq, tagsGetErrno (f_seq));
			failed = 1;
			break;
		}
		if (r_bin != TagSuccess)
		{
			/* Verify behavior of one extra tagsFindNext() after failure. */
			r_bin = tagsFindNext (f_bin, &e_bin);
			r_seq = tagsFindNext (f_seq, &e_seq);
			if (r_bin != r_seq || tagsGetErrno (f_bin) != tagsGetErrno (f_seq))
			{
				fprintf (stderr,
						 "post-failure mismatch on %s key=<%s> opts=%d sort=%d: "
						 "bin=%d(err=%d) seq=%d(err=%d)\n",
						 path, key, opts, (int) sort_type,
						 (int) r_bin, tagsGetErrno (f_bin),
						 (int) r_seq, tagsGetErrno (f_seq));
				failed = 1;
			}
			break;
		}
		if (strcmp (e_bin.name, e_seq.name) != 0 ||
			strcmp (e_bin.file, e_seq.file) != 0 ||
			e_bin.address.lineNumber != e_seq.address.lineNumber)
		{
			fprintf (stderr,
					 "entry mismatch on %s key=<%s> opts=%d sort=%d step=%d: "
					 "bin=(%s,%s,%lu) seq=(%s,%s,%lu)\n",
					 path, key, opts, (int) sort_type, step,
					 e_bin.name, e_bin.file, e_bin.address.lineNumber,
					 e_seq.name, e_seq.file, e_seq.address.lineNumber);
			failed = 1;
			break;
		}
		step++;
		r_bin = tagsFindNext (f_bin, &e_bin);
		r_seq = tagsFindNext (f_seq, &e_seq);
	}

	tagsClose (f_bin);
	tagsClose (f_seq);
	return failed;
}

static int
check_keys (const char *path, tagSortType sort_type,
			const char **keys, size_t n_keys)
{
	int base_opt = (sort_type == TAG_FOLDSORTED) ? TAG_IGNORECASE : TAG_OBSERVECASE;
	int match_opts[] = { TAG_FULLMATCH, TAG_PARTIALMATCH };

	for (size_t m = 0; m < sizeof (match_opts) / sizeof (match_opts[0]); m++)
	{
		for (size_t i = 0; i < n_keys; i++)
		{
			if (compare_search (path, keys[i], base_opt | match_opts[m], sort_type) != 0)
				return 1;
		}
	}
	return 0;
}

static int
write_repeated (FILE *fp, int ch, size_t count)
{
	for (size_t i = 0; i < count; i++)
	{
		if (fputc (ch, fp) == EOF)
			return 1;
	}
	return 0;
}

static int
write_tag_line (FILE *fp, const char *name, const char *file,
				unsigned long lineno, size_t pad_len, const char *eol)
{
	if (fprintf (fp, "%s\t%s\t%lu;\"\tf", name, file, lineno) < 0)
		return 1;
	if (pad_len > 0)
	{
		if (fputs ("\tk:", fp) == EOF || write_repeated (fp, 'x', pad_len) != 0)
			return 1;
	}
	if (fputs (eol, fp) == EOF)
		return 1;
	return 0;
}

static int
test_issue59_reproducer (void)
{
	const char *keys[] = {
		"!_TAG_FILE_FORMAT",
		"A",
		"Available value types",
		"B",
		"Bas",
		"Base",
		"Bash",
		"Bash completion",
		"Z",
		""
	};

	return check_keys ("./long-tag-line.tags", TAG_SORTED,
					   keys, sizeof (keys) / sizeof (keys[0]));
}

static int
test_long_last_line (void)
{
	FILE *fp = fopen (TMP_TAGS, "wb");
	if (!fp)
		return 1;

	int err = 0;
	err |= write_tag_line (fp, "a", "f.c", 1, 0, "\n");
	err |= write_tag_line (fp, "b", "f.c", 2, 1024, "\n");
	if (fclose (fp) != 0 || err)
		return 1;

	const char *keys[] = { "a", "b", "c", "0", "" };
	int r = check_keys (TMP_TAGS, TAG_SORTED, keys, sizeof (keys) / sizeof (keys[0]));
	remove (TMP_TAGS);
	return r;
}

static int
test_huge_flanking_lines (void)
{
	FILE *fp = fopen (TMP_TAGS, "wb");
	if (!fp)
		return 1;

	int err = 0;
	err |= write_tag_line (fp, "a", "f.c", 1, 100000, "\n");
	err |= write_tag_line (fp, "b", "f.c", 2, 0, "\n");
	err |= write_tag_line (fp, "c", "f.c", 3, 100000, "");
	if (fclose (fp) != 0 || err)
		return 1;

	const char *keys[] = { "a", "b", "c", "d", "0", "" };
	int r = check_keys (TMP_TAGS, TAG_SORTED, keys, sizeof (keys) / sizeof (keys[0]));
	remove (TMP_TAGS);
	return r;
}

static int
test_duplicates_at_start (void)
{
	FILE *fp = fopen (TMP_TAGS, "wb");
	if (!fp)
		return 1;

	int err = 0;
	err |= write_tag_line (fp, "a", "f.c", 1, 0, "\n");
	err |= write_tag_line (fp, "a", "f.c", 2, 0, "\n");
	err |= write_tag_line (fp, "a", "f.c", 3, 800, "\n");
	err |= write_tag_line (fp, "b", "f.c", 4, 0, "\n");
	if (fclose (fp) != 0 || err)
		return 1;

	const char *keys[] = { "a", "b", "c", "0", "" };
	int r = check_keys (TMP_TAGS, TAG_SORTED, keys, sizeof (keys) / sizeof (keys[0]));
	remove (TMP_TAGS);
	return r;
}

static int
test_crlf_and_empty_lines (void)
{
	FILE *fp = fopen (TMP_TAGS, "wb");
	if (!fp)
		return 1;

	int err = 0;
	err |= (fputs ("\r\n", fp) == EOF);
	err |= write_tag_line (fp, "Alpha", "f1.c", 1, 100, "\r\n");
	err |= (fputs ("\temptyname\t0\r\n", fp) == EOF);
	err |= write_tag_line (fp, "alpha", "f2.c", 2, 600, "\r\n");
	err |= write_tag_line (fp, "Beta", "f3.c", 3, 50, "\r\n");
	err |= (fputs ("\r\n", fp) == EOF);
	err |= write_tag_line (fp, "gamma", "f4.c", 4, 900, "");
	if (fclose (fp) != 0 || err)
		return 1;

	const char *keys[] = { "a", "alpha", "al", "b", "beta", "g", "gamma", "z", "" };
	int r = check_keys (TMP_TAGS, TAG_FOLDSORTED, keys, sizeof (keys) / sizeof (keys[0]));
	remove (TMP_TAGS);
	return r;
}

int
main (void)
{
	char *srcdir = getenv ("srcdir");
	if (srcdir)
	{
		if (chdir (srcdir) == -1)
		{
			perror ("chdir");
			return 99;
		}
	}

	if (test_issue59_reproducer () != 0)
		return 1;
	if (test_long_last_line () != 0)
		return 1;
	if (test_huge_flanking_lines () != 0)
		return 1;
	if (test_duplicates_at_start () != 0)
		return 1;
	if (test_crlf_and_empty_lines () != 0)
		return 1;

	return 0;
}
