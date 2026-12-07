/*
 * Regression test for parse_htmlblock() and htmlblock_is_end() reporting a
 * raw HTML block that is one byte longer than the window they were handed.
 *
 * is_empty() returns the length of an empty line including the newline that
 * ends it, and it counts that newline even when the data stops before it. The
 * HTML block paths add that value to an offset and hand the result to the
 * blockhtml callback as a block length, so for a window that ends in spaces,
 * or ends right after the closing tag, the callback reads and emits the byte
 * that follows the window.
 *
 * The input below is a block list item whose first line carries a {@list}
 * block attribute. parse_listitem() strips the attribute and calls
 * parse_block() on just "<div>x</div>", a 12 byte window inside a longer work
 * buffer whose next byte is the space in front of "{@list .c}", so the leaked
 * byte is deterministic here. The same off by one is reachable through a
 * footnote definition whose content ends in spaces at end of input, where the
 * byte read instead comes from uninitialized heap.
 */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>

#include "buffer.h"
#include "document.h"
#include "html.h"

static int failures = 0;

static hoedown_buffer *
render(const char *input, hoedown_extensions ext)
{
	hoedown_buffer *ob = hoedown_buffer_new(64);
	hoedown_renderer *renderer = hoedown_html_renderer_new((hoedown_html_flags)0, 0);
	hoedown_document *doc = hoedown_document_new(
		renderer, ext, /*max_nesting=*/16, /*attr_activation=*/0,
		/*user_block=*/NULL, /*meta=*/NULL);

	hoedown_document_render(doc, ob, (const uint8_t *)input, strlen(input));

	hoedown_document_free(doc);
	hoedown_html_renderer_free(renderer);

	return ob;
}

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
	static const char li_block[] =
		"- <div>x</div> {@list .c}\n"
		"\n"
		"  more\n";

	hoedown_buffer *ob;
	const char *out;

	ob = render(li_block, (hoedown_extensions)HOEDOWN_EXT_SPECIAL_ATTRIBUTE);
	out = hoedown_buffer_cstr(ob);

	check("raw HTML block stops at the end of its window",
		strstr(out, "<div>x</div>\n") != NULL, ob);
	check("no byte copied from past the end of the window",
		strstr(out, "<div>x</div> ") == NULL, ob);

	hoedown_buffer_free(ob);

	if (failures) {
		fprintf(stderr, "%d check(s) failed\n", failures);
		return 1;
	}

	printf("ok\n");

	return 0;
}
