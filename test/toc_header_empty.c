/*
 * Regression test for the header id counter leaked by rndr_header_id(), and
 * for the null dereference on the same path.
 *
 * toc_header() handed content->data and content->size to rndr_header_id()
 * without looking at content, so an ATX header that carries no rendered
 * content at all ("# #") faulted, and a header whose content renders to zero
 * bytes ("# [](b)") reached hoedown_hash_add() with a null key.  That call
 * refuses the insert and returns non-zero, but rndr_header_id() ignored the
 * result, so the counter it had just allocated was never taken over by the
 * hash and never freed.  The hash belongs to the renderer rather than to the
 * document, so nothing reclaimed those counters later either.
 *
 * The documents are rendered repeatedly through one renderer, the way a
 * process that serves documents uses the library.  Built with
 * AddressSanitizer; its LeakSanitizer pass reports the lost counters and
 * fails the run before the fix.  The rendered output is checked as well, so
 * the test still says something where leak detection is unavailable.
 */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>

#include "buffer.h"
#include "document.h"
#include "html.h"

static int failures = 0;

static void
check(const char *what, int ok, const hoedown_buffer *ob)
{
	if (ok)
		return;

	failures++;
	fprintf(stderr, "FAIL: %s\n--- output ---\n%.*s\n--------------\n",
		what, (int)ob->size, (const char *)ob->data);
}

/* render doc through one TOC renderer, count times over */
static void
render_toc(const char *what, const char *markdown, const char *expect, int count)
{
	hoedown_renderer *renderer = hoedown_html_toc_renderer_new(6);
	hoedown_document *doc = hoedown_document_new(
		renderer, (hoedown_extensions)0, /*max_nesting=*/16,
		/*attr_activation=*/0, /*user_block=*/NULL, /*meta=*/NULL);
	hoedown_buffer *ob = hoedown_buffer_new(64);
	int i;

	for (i = 0; i < count; i++) {
		hoedown_buffer_reset(ob);
		hoedown_document_render(doc, ob, (const uint8_t *)markdown,
			strlen(markdown));
		check(what, strstr(hoedown_buffer_cstr(ob), expect) != NULL, ob);
	}

	hoedown_buffer_free(ob);
	hoedown_document_free(doc);
	hoedown_html_renderer_free(renderer);
}

int
main(void)
{
	/* a header with no content reaches toc_header() with content == NULL */
	render_toc("a header with no content renders an empty anchor",
		"# #\n", "<a href=\"#\"></a>", 3);

	/* a header whose content renders to nothing has a zero length id */
	render_toc("a header with empty content renders an empty anchor",
		"# [](b)\n", "<a href=\"#\"></a>", 3);

	/* headers that do produce an id are unaffected */
	render_toc("a header with content keeps its generated id",
		"# Title\n", "<a href=\"#title\">Title</a>", 1);
	render_toc("repeated headers keep their disambiguating suffix",
		"# Title\n\n# Title\n", "<a href=\"#title-1\">Title</a>", 1);

	if (failures) {
		fprintf(stderr, "%d check(s) failed\n", failures);
		return 1;
	}

	printf("ok\n");

	return 0;
}
