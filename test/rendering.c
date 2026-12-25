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

static void
test_attributes(void)
{
	const unsigned int ext = HOEDOWN_EXT_SPECIAL_ATTRIBUTE;

	/* only whole names are special */
	html("# h {i=red}\n", "<h1 i=\"red\">h</h1>\n", ext, 0);
	html("# h {cl=red}\n", "<h1 cl=\"red\">h</h1>\n", ext, 0);
	html("# h {=quux}\n", "<h1>h</h1>\n", ext, 0);
	html("# h {ID=a Class=b}\n", "<h1 id=\"a\" class=\"b\">h</h1>\n", ext, 0);
	/* spaces after the block */
	html("Text {@paragraph #id .c}   \n", "<p id=\"id\" class=\"c\">Text</p>\n", ext, 0);
	html("C# {@paragraph #id}\n", "<p id=\"id\">C#</p>\n", ext, 0);
	html("    code  \n", "<pre><code>code  \n</code></pre>\n", ext, 0);
	/* '#' only closes atx headers */
	html("C# {#id}\n===\n", "<h1 id=\"id\">C#</h1>\n", ext, 0);
	html("# C # {#id}\n", "<h1 id=\"id\">C</h1>\n", ext, 0);
	html("# C\\# {#id}\n", "<h1 id=\"id\">C#</h1>\n", ext, 0);
	html("Term# {.c}\n: Def\n", "<dl>\n<dt class=\"c\">Term#</dt>\n<dd>Def</dd>\n</dl>\n",
		ext | HOEDOWN_EXT_DEFINITION_LISTS, 0);
	/* one escaped brace is enough */
	html("* x \\{#id}\n", "<ul>\n<li>x {#id}</li>\n</ul>\n", ext, 0);
	html("* x {#id\\}\n", "<ul>\n<li>x {#id}</li>\n</ul>\n", ext, 0);
	html("* x \\\\{#id}\n", "<ul>\n<li id=\"id\">x \\</li>\n</ul>\n", ext, 0);
	/* '}' as the activation character */
	render(hoedown_html_renderer_new(0, 0), "`x`{}\n", "<p><code>x</code>{}</p>\n", NULL, ext, '}');
	render(hoedown_html_renderer_new(0, 0), "# h {}\n", "<h1>h {}</h1>\n", NULL, ext, '}');
	render(hoedown_html_renderer_new(0, 0), "# h {} .c}\n", "<h1 class=\"c\">h</h1>\n", NULL, ext, '}');
}

int
main(void)
{
	test_extension_flags();
	test_attributes();

	if (failures) {
		printf("%d failed\n", failures);
		return 1;
	}
	printf("ok\n");
	return 0;
}
