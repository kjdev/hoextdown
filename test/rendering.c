/*
 * Byte-exact rendering tests.
 *
 * test/runner.py compares documents after passing them through tidy, which
 * repairs unbalanced tags and normalizes whitespace.  The cases below depend
 * on exactly those details, so they compare the raw output instead.  Inputs
 * are copied into exactly sized allocations for AddressSanitizer.
 */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>

#include "document.h"
#include "html.h"

static int failures = 0;

static void
check(const char *input, const hoedown_buffer *ob, const char *expected)
{
	size_t size = strlen(expected);

	if (ob->size == size && (size == 0 || memcmp(ob->data, expected, size) == 0))
		return;

	failures++;
	printf("FAILED: %s\n--- expected\n%s\n--- got\n%.*s\n---\n",
		input, expected, (int)ob->size, ob->size ? (char *)ob->data : "");
}

static uint8_t *
copy_input(const char *input, size_t size)
{
	uint8_t *in = malloc(size ? size : 1);
	memcpy(in, input, size);
	return in;
}

static void
render(hoedown_renderer *renderer, const char *input, const char *expected,
	const char *expected_meta, unsigned int extensions, uint8_t attr_activation)
{
	size_t size = strlen(input);
	uint8_t *in = copy_input(input, size);
	hoedown_buffer *ob = hoedown_buffer_new(64);
	hoedown_buffer *meta = hoedown_buffer_new(64);
	hoedown_document *doc = hoedown_document_new(renderer, extensions, 16,
		attr_activation, NULL, meta);

	hoedown_document_render(doc, ob, in, size);
	check(input, ob, expected);
	if (expected_meta)
		check(input, meta, expected_meta);

	hoedown_document_free(doc);
	hoedown_buffer_free(meta);
	hoedown_buffer_free(ob);
	hoedown_html_renderer_free(renderer);
	free(in);
}

static void
html(const char *input, const char *expected, unsigned int extensions, unsigned int flags)
{
	render(hoedown_html_renderer_new(flags, 0), input, expected, NULL, extensions, 0);
}

static void
test_extension_flags(void)
{
	/* the two options must not enable each other */
	html("a_b_c\n", "<p>a<em>b</em>c</p>\n", HOEDOWN_EXT_BLOCKQUOTE_EMPTY_LINE, 0);
	html("a_b_c\n", "<p>a_b_c</p>\n", HOEDOWN_EXT_NO_INTRA_UNDERLINE_EMPHASIS, 0);
	html("> a\n\n> b\n",
		"<blockquote>\n<p>a</p>\n\n<p>b</p>\n</blockquote>\n",
		HOEDOWN_EXT_NO_INTRA_UNDERLINE_EMPHASIS, 0);
}

int
main(void)
{
	test_extension_flags();

	if (failures) {
		printf("%d failed\n", failures);
		return 1;
	}
	printf("ok\n");
	return 0;
}
