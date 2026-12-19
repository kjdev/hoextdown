/*
 * Regression test for link and footnote reference labels being resolved by a
 * 32 bit hash alone.
 *
 * find_link_ref() and find_footnote_ref() in src/document.c walked the stored
 * references and returned the first one whose `id` matched the hash of the
 * label being looked up, without ever comparing the label itself.  The hash is
 * the sdbm variant h = c + h * 65599 computed in hash_link_ref(), so two
 * different labels that share a hash are indistinguishable: the labels below
 * both hash to 0x51bfffa7.  A document that mixes trusted and untrusted
 * markdown could therefore have a colliding definition take over a reference
 * and send a link to an attacker chosen URL, or swap a footnote body.
 *
 * Each case renders a whole document so the lookup runs through the real
 * reference table, and the final case pins the case-insensitive matching that
 * hash_link_ref() has always provided.
 */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>

#include "buffer.h"
#include "document.h"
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

/* the hash hoedown computes for a reference label */
static unsigned int
label_hash(const char *label)
{
	const unsigned char *p = (const unsigned char *)label;
	unsigned int hash = 0;

	for (; *p; ++p)
		hash = tolower(*p) + (hash << 6) + (hash << 16) - hash;

	return hash;
}

/* render a document and look for expected, and for the absence of rejected */
static void
check_render(const char *what, const char *markdown,
	hoedown_extensions extensions, const char *expected, const char *rejected)
{
	hoedown_renderer *renderer;
	hoedown_document *doc;
	hoedown_buffer *ob = hoedown_buffer_new(64);
	const char *out;

	renderer = hoedown_html_renderer_new((hoedown_html_flags)0, 0);
	doc = hoedown_document_new(renderer, extensions, 16, 0, NULL, NULL);

	hoedown_document_render(doc, ob, (const uint8_t *)markdown, strlen(markdown));
	out = hoedown_buffer_cstr(ob);

	if (strstr(out, expected) == NULL ||
		(rejected != NULL && strstr(out, rejected) != NULL)) {
		failures++;
		fprintf(stderr, "FAIL: %s\n  expected: %s\n  rendered: %s\n",
			what, expected, out);
	}

	hoedown_document_free(doc);
	hoedown_html_renderer_free(renderer);
	hoedown_buffer_free(ob);
}

int
main(void)
{
	/* the two labels used below are only interesting while they collide */
	check("release and cfe5x57 still share a hash",
		label_hash("release") == label_hash("cfe5x57"));

	/* a reference link resolves to the definition that carries its label */
	check_render("reference link keeps its own target",
		"[Download][release]\n"
		"\n"
		"[release]: https://example.com/safe\n"
		"[cfe5x57]: https://evil.example/payload\n",
		(hoedown_extensions)0,
		"https://example.com/safe", "https://evil.example/payload");

	/* and so does a shortcut reference */
	check_render("shortcut reference keeps its own target",
		"[release]\n"
		"\n"
		"[release]: https://example.com/safe\n"
		"[cfe5x57]: https://evil.example/payload\n",
		(hoedown_extensions)0,
		"https://example.com/safe", "https://evil.example/payload");

	/* a footnote reference keeps its own body, whichever is defined first */
	check_render("footnote keeps its own definition",
		"Text[^release]\n"
		"\n"
		"[^cfe5x57]: attacker footnote\n"
		"[^release]: real footnote\n",
		(hoedown_extensions)HOEDOWN_EXT_FOOTNOTES,
		"real footnote", "attacker footnote");

	/* an unresolved label is still left alone rather than borrowing a target */
	check_render("colliding label alone does not resolve",
		"[Download][release]\n"
		"\n"
		"[cfe5x57]: https://evil.example/payload\n",
		(hoedown_extensions)0,
		"[Download][release]", "https://evil.example/payload");

	/* labels that really do match are compared case insensitively */
	check_render("labels stay case insensitive",
		"[Download][Release]\n"
		"\n"
		"[release]: https://example.com/safe\n",
		(hoedown_extensions)0,
		"https://example.com/safe", NULL);

	if (failures) {
		fprintf(stderr, "%d check(s) failed\n", failures);
		return 1;
	}

	printf("ok\n");

	return 0;
}
