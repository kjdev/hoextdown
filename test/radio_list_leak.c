/*
 * Regression test for the radio group name buffer leaked by rndr_list().
 *
 * With HOEDOWN_HTML_USE_RADIO_LIST enabled, a list whose items begin with
 * "( )" or "(x)" is rendered with a fixed "radio-list-00000000" name thunk on
 * every <input>, and rndr_list() then allocates a buffer holding the real
 * per-list name and rewrites the thunk with it.  That buffer was never
 * released, so one allocation was lost for every radio list in every document
 * the renderer processed.  Built with AddressSanitizer; its LeakSanitizer pass
 * reports the lost allocations and fails the run before the fix.
 *
 * The document is rendered repeatedly through one renderer, the way a process
 * that serves documents uses the library, so that nothing can reclaim the
 * buffer in between.  The rendered output is checked as well, so the test
 * still says something where leak detection is unavailable.
 */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>

#include "buffer.h"
#include "document.h"
#include "html.h"

/* the placeholder rndr_listitem() emits, private to src/html.c */
#define RADIO_NAME_THUNK "radio-list-00000000"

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

int
main(void)
{
	static const char radio_list[] =
		"- ( ) a\n"
		"- (x) b\n";

	hoedown_renderer *renderer = hoedown_html_renderer_new(
		HOEDOWN_HTML_USE_RADIO_LIST, 0);
	hoedown_document *doc = hoedown_document_new(
		renderer, (hoedown_extensions)0, /*max_nesting=*/16,
		/*attr_activation=*/0, /*user_block=*/NULL, /*meta=*/NULL);
	hoedown_buffer *ob = hoedown_buffer_new(64);
	int i;

	for (i = 0; i < 3; i++) {
		const char *out;

		hoedown_buffer_reset(ob);
		hoedown_document_render(doc, ob, (const uint8_t *)radio_list,
			sizeof radio_list - 1);
		out = hoedown_buffer_cstr(ob);

		check("the radio inputs carry a generated group name",
			strstr(out, "name=\"radio-list-") != NULL, ob);
		check("no name thunk is left in the output",
			strstr(out, RADIO_NAME_THUNK) == NULL, ob);
	}

	hoedown_buffer_free(ob);
	hoedown_document_free(doc);
	hoedown_html_renderer_free(renderer);

	if (failures) {
		fprintf(stderr, "%d check(s) failed\n", failures);
		return 1;
	}

	printf("ok\n");

	return 0;
}
