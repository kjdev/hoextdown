/*
 * Regression test for reference resolution scaling.
 *
 * Link reference definitions used to live in a fixed 8-bucket table
 * and footnote definitions in a plain list, so resolving N
 * references in a document with N definitions scanned O(N) entries
 * per lookup.  Header ids had the same shape through a hash table
 * that never grew past its initial 255 buckets.  All three are now
 * indexed by tables that grow with the number of entries and are
 * keyed with a fresh seed per render, so labels crafted to
 * collide under one seed do not collide under the next.
 *
 * This renders documents with several thousand definitions (enough
 * to force multiple grows) and pins the observable semantics that
 * must not change while rehashing: a duplicated link label still
 * resolves to its most recent definition, a duplicated footnote
 * label to its first, header id suffixes keep counting up, and a
 * document object can be reused for a second render.
 */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>

#include "buffer.h"
#include "document.h"
#include "html.h"

#define COUNT 5000

static int failures = 0;

static void
check(const char *what, int ok, const char *out)
{
	if (ok)
		return;
	failures++;
	fprintf(stderr, "FAIL: %s\n  rendered tail: %.200s\n", what,
		out && strlen(out) > 200 ? out + strlen(out) - 200 : out);
}

static char *
render(hoedown_document *doc, const char *markdown)
{
	hoedown_buffer *ob = hoedown_buffer_new(64);
	char *copy;

	hoedown_document_render(doc, ob,
		(const uint8_t *)markdown, strlen(markdown));
	copy = strdup(hoedown_buffer_cstr(ob));
	hoedown_buffer_free(ob);
	return copy;
}

int
main(void)
{
	hoedown_renderer *renderer;
	hoedown_document *doc;
	hoedown_buffer *md = hoedown_buffer_new(64);
	char line[128];
	char *out;
	int i;

	/* many link definitions, resolved in reverse order, plus a
	 * duplicated label whose most recent definition must win */
	for (i = COUNT - 1; i >= 0; --i) {
		snprintf(line, sizeof(line), "[x%d][r%d] ", i, i);
		hoedown_buffer_puts(md, line);
	}
	hoedown_buffer_puts(md, "[dup][dup]\n\n");
	for (i = 0; i < COUNT; ++i) {
		snprintf(line, sizeof(line),
			"[r%d]: https://example.com/%d\n", i, i);
		hoedown_buffer_puts(md, line);
	}
	hoedown_buffer_puts(md,
		"[dup]: https://example.com/first\n"
		"[dup]: https://example.com/second\n");

	renderer = hoedown_html_renderer_new((hoedown_html_flags)0, 0);
	doc = hoedown_document_new(renderer, (hoedown_extensions)0, 16, 0, NULL, NULL);
	out = render(doc, hoedown_buffer_cstr(md));
	check("first link definition resolves",
		strstr(out, "href=\"https://example.com/0\"") != NULL, out);
	snprintf(line, sizeof(line), "href=\"https://example.com/%d\"", COUNT - 1);
	check("last link definition resolves", strstr(out, line) != NULL, out);
	check("duplicated link label keeps most recent definition",
		strstr(out, "href=\"https://example.com/second\"") != NULL &&
		strstr(out, "href=\"https://example.com/first\"") == NULL, out);

	/* the per-render hash seeds must not change the output:
	 * rendering the same document again, on the same document
	 * object, produces byte-identical HTML */
	{
		char *again = render(doc, hoedown_buffer_cstr(md));
		check("seeded tables render identically on re-render",
			strcmp(out, again) == 0, again);
		free(again);
	}
	free(out);

	/* reusing the document must not leak the previous table */
	out = render(doc, "[only][only]\n\n[only]: https://example.com/only\n");
	check("document reuse resolves only the new definitions",
		strstr(out, "href=\"https://example.com/only\"") != NULL &&
		strstr(out, "example.com/second") == NULL, out);
	free(out);
	hoedown_document_free(doc);
	hoedown_html_renderer_free(renderer);
	hoedown_buffer_free(md);

	/* many footnote definitions, used in reverse order, plus a
	 * duplicated label whose first definition must win */
	md = hoedown_buffer_new(64);
	for (i = COUNT - 1; i >= 0; --i) {
		snprintf(line, sizeof(line), "[^f%d] ", i);
		hoedown_buffer_puts(md, line);
	}
	hoedown_buffer_puts(md, "[^dup]\n\n");
	for (i = 0; i < COUNT; ++i) {
		snprintf(line, sizeof(line), "[^f%d]: note %d\n", i, i);
		hoedown_buffer_puts(md, line);
	}
	hoedown_buffer_puts(md, "[^dup]: first note\n[^dup]: second note\n");

	renderer = hoedown_html_renderer_new((hoedown_html_flags)0, 0);
	doc = hoedown_document_new(renderer,
		(hoedown_extensions)HOEDOWN_EXT_FOOTNOTES, 16, 0, NULL, NULL);
	out = render(doc, hoedown_buffer_cstr(md));
	check("first footnote definition resolves",
		strstr(out, "note 0") != NULL, out);
	snprintf(line, sizeof(line), "note %d", COUNT - 1);
	check("last footnote definition resolves", strstr(out, line) != NULL, out);
	check("duplicated footnote label keeps first definition",
		strstr(out, "first note") != NULL &&
		strstr(out, "second note") == NULL, out);
	free(out);
	hoedown_document_free(doc);
	hoedown_html_renderer_free(renderer);
	hoedown_buffer_free(md);

	/* many generated header ids, including repeats that need
	 * suffixed ids, through the growing header-id hash */
	md = hoedown_buffer_new(64);
	for (i = 0; i < COUNT; ++i) {
		snprintf(line, sizeof(line), "# head %d\n\n", i);
		hoedown_buffer_puts(md, line);
	}
	for (i = 0; i < 100; ++i)
		hoedown_buffer_puts(md, "# repeated\n\n");

	renderer = hoedown_html_renderer_new(HOEDOWN_HTML_HEADER_ID, 0);
	doc = hoedown_document_new(renderer, (hoedown_extensions)0, 16, 0, NULL, NULL);
	out = render(doc, hoedown_buffer_cstr(md));
	snprintf(line, sizeof(line), "id=\"head-%d\"", COUNT - 1);
	check("last header id is generated", strstr(out, line) != NULL, out);
	check("repeated header ids keep counting up",
		strstr(out, "id=\"repeated-99\"") != NULL, out);
	free(out);
	hoedown_document_free(doc);
	hoedown_html_renderer_free(renderer);
	hoedown_buffer_free(md);

	if (failures) {
		fprintf(stderr, "%d check(s) failed\n", failures);
		return 1;
	}
	printf("ok\n");
	return 0;
}
