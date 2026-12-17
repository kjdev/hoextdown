/*
 * Regression test for hoedown_buffer_prefix() accepting a buffer that is
 * shorter than the prefix it is compared against.
 *
 * The comparison loop is bounded by buf->size and the only check for the end
 * of the prefix is prefix[i] == 0 inside that loop, so a buffer that runs out
 * first reached the success return and was reported as starting with the
 * prefix.  rndr_autolink() in src/html.c trusts that answer to skip a leading
 * "mailto:" and renders link->data + 7 for link->size - 7 bytes, so a link
 * shorter than seven bytes became a read of nearly SIZE_MAX bytes beginning
 * past the end of the allocation.
 *
 * The buffers below point at exactly sized heap allocations with no trailing
 * NUL, so AddressSanitizer reports the over-read instead of quietly picking up
 * adjacent heap bytes.
 */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>

#include "buffer.h"
#include "html.h"

static int failures = 0;

static void
check(const char *what, int ok)
{
	if (ok)
		return;

	failures++;
	fprintf(stderr, "FAIL: %s\n", what);
}

/* compare exactly len bytes of text against prefix */
static int
prefix_of(const char *text, size_t len, const char *prefix)
{
	hoedown_buffer buf = { NULL, 0, 0, 0, NULL, NULL, NULL };
	int ret;

	buf.data = malloc(len ? len : 1);
	memcpy(buf.data, text, len);
	buf.size = len;

	ret = hoedown_buffer_prefix(&buf, prefix);

	free(buf.data);

	return ret;
}

/* render an autolink of exactly len bytes through the HTML renderer */
static void
autolink(const char *text, size_t len, const char *expect)
{
	hoedown_renderer *renderer;
	hoedown_renderer_data data;
	hoedown_buffer link = { NULL, 0, 0, 0, NULL, NULL, NULL };
	hoedown_buffer *ob = hoedown_buffer_new(64);
	const char *out;

	renderer = hoedown_html_renderer_new((hoedown_html_flags)0, 0);
	data.opaque = renderer->opaque;

	link.data = malloc(len);
	memcpy(link.data, text, len);
	link.size = len;

	renderer->autolink(ob, &link, HOEDOWN_AUTOLINK_NORMAL, &data);
	out = hoedown_buffer_cstr(ob);

	if (strcmp(out, expect) != 0) {
		failures++;
		fprintf(stderr, "FAIL: autolink of \"%.*s\"\n  expected: %s\n  rendered: %s\n",
			(int)len, text, expect, out);
	}

	free(link.data);
	hoedown_buffer_free(ob);
	hoedown_html_renderer_free(renderer);
}

int
main(void)
{
	/* a buffer shorter than the prefix does not start with it */
	check("\"\" does not start with mailto:",
		prefix_of("", 0, "mailto:") != 0);
	check("\"m\" does not start with mailto:",
		prefix_of("m", 1, "mailto:") != 0);
	check("\"mail\" does not start with mailto:",
		prefix_of("mail", 4, "mailto:") != 0);
	check("\"mailto\" does not start with mailto:",
		prefix_of("mailto", 6, "mailto:") != 0);

	/* buffers long enough to hold the prefix compare as before */
	check("\"mailto:\" starts with mailto:",
		prefix_of("mailto:", 7, "mailto:") == 0);
	check("\"mailto:x\" starts with mailto:",
		prefix_of("mailto:x", 8, "mailto:") == 0);
	check("\"mailtp:\" does not start with mailto:",
		prefix_of("mailtp:", 7, "mailto:") != 0);

	/* rndr_autolink() skips the scheme only when the link really carries it */
	autolink("mail", 4, "<a href=\"mail\">mail</a>");
	autolink("mailto:x@y.z", 12, "<a href=\"mailto:x@y.z\">x@y.z</a>");

	if (failures) {
		fprintf(stderr, "%d check(s) failed\n", failures);
		return 1;
	}

	printf("ok\n");

	return 0;
}
