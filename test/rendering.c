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
toc(const char *input, const char *expected)
{
	render(hoedown_html_toc_renderer_new(6), input, expected, NULL,
		HOEDOWN_EXT_SPECIAL_ATTRIBUTE | HOEDOWN_EXT_FOOTNOTES, 0);
}

static void
test_header_ids(void)
{
	/* a header is not a repetition of a longer one */
	html("# re\n\n# r\n", "<h1 id=\"re\">re</h1>\n\n<h1 id=\"r\">r</h1>\n",
		0, HOEDOWN_HTML_HEADER_ID);
	/* different headers can have the same id */
	html("# a b\n\n# a-b\n", "<h1 id=\"a-b\">a b</h1>\n\n<h1 id=\"a-b-1\">a-b</h1>\n",
		0, HOEDOWN_HTML_HEADER_ID);
	/* an id that isn't used isn't taken */
	html("# Foo {#bar}\n\n# Foo\n", "<h1 id=\"bar\">Foo</h1>\n\n<h1 id=\"foo\">Foo</h1>\n",
		HOEDOWN_EXT_SPECIAL_ATTRIBUTE, HOEDOWN_HTML_HEADER_ID);
	toc("# Foo {#bar}\n\n# Foo\n",
		"<ul>\n<li>\n<a href=\"#bar\">Foo</a>\n</li>\n<li>\n<a href=\"#foo\">Foo</a>\n</li>\n</ul>\n");
	/* spaces at the end of the line */
	html("# H ### \n", "<h1 id=\"h\">H</h1>\n", 0, HOEDOWN_HTML_HEADER_ID);
	html("H   \n===\n", "<h1 id=\"h\">H</h1>\n", 0, HOEDOWN_HTML_HEADER_ID);
	/* and a numbered id can already be taken */
	html("# a\n\n# a-1\n\n# a\n",
		"<h1 id=\"a\">a</h1>\n\n<h1 id=\"a-1\">a-1</h1>\n\n<h1 id=\"a-2\">a</h1>\n",
		0, HOEDOWN_HTML_HEADER_ID);
}

static void
test_toc(void)
{
	/* attributes without an id */
	toc("# Title {.cls}\n", "<ul>\n<li>\n<a href=\"#title\">Title</a>\n</li>\n</ul>\n");
	toc("# h {color=#fff}\n", "<ul>\n<li>\n<a href=\"#h\">h</a>\n</li>\n</ul>\n");
	toc("# h {.cls #x}\n", "<ul>\n<li>\n<a href=\"#x\">h</a>\n</li>\n</ul>\n");
	/* nested headers are not listed, but do count as repetitions */
	toc("> # A\n\n# B\n", "<ul>\n<li>\n<a href=\"#b\">B</a>\n</li>\n</ul>\n");
	toc("> # A\n\n# A\n", "<ul>\n<li>\n<a href=\"#a-1\">A</a>\n</li>\n</ul>\n");
	toc("- # A\n\n# B\n", "<ul>\n<li>\n<a href=\"#b\">B</a>\n</li>\n</ul>\n");
	/* ids that end up empty are numbered as in the document */
	toc("# !\n\n# ?\n", "<ul>\n<li>\n<a href=\"#\">!</a>\n</li>\n<li>\n<a href=\"#-1\">?</a>\n</li>\n</ul>\n");
	html("# !\n\n# ?\n", "<h1>!</h1>\n\n<h1 id=\"-1\">?</h1>\n", 0, HOEDOWN_HTML_HEADER_ID);
	/* an empty header after a 64 byte one, which fills the reused buffer */
	toc("# aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\n\n{}\n===\n",
		"<ul>\n<li>\n<a href=\"#aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\">"
		"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa</a>\n"
		"</li>\n<li>\n<a href=\"#\"></a>\n</li>\n</ul>\n");
	toc("## ##\n", "<ul>\n<li>\n<ul>\n<li>\n<a href=\"#\"></a>\n</li>\n</ul>\n</li>\n</ul>\n");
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

static void
test_references(void)
{
	const unsigned int ext = HOEDOWN_EXT_SPECIAL_ATTRIBUTE;

	/* CRLF is a single line ending */
	html("[a]:\r\n/url\r\n\r\n[a]\r\n", "<p><a href=\"/url\">a</a></p>\n", 0, 0);
	html("[a]: /url\r\n\"t\"\r\n\r\n[a]\r\n", "<p><a href=\"/url\" title=\"t\">a</a></p>\n", 0, 0);
	html("[a]: /url (t)\r\n\r\n[a]\r\n", "<p><a href=\"/url\" title=\"t\">a</a></p>\n", 0, 0);
	/* only enclosing angle brackets are removed */
	html("[a]: /url>\n\n[a]\n", "<p><a href=\"/url%3E\">a</a></p>\n", 0, 0);
	html("[a]: </url>\n\n[a]\n", "<p><a href=\"/url\">a</a></p>\n", 0, 0);
	/* tabs are spacing */
	html("[a]:\t/url\t\"t\"\t\n\n[a]\n", "<p><a href=\"/url\" title=\"t\">a</a></p>\n", 0, 0);
	/* titles in parentheses */
	html("[a]: /url (t) {#id}\n\n[a]\n", "<p><a href=\"/url\" title=\"t\" id=\"id\">a</a></p>\n", ext, 0);
	html("[a]: /url (t (u) v) {#id}\n\n[a]\n", "<p><a href=\"/url\" title=\"t (u) v\" id=\"id\">a</a></p>\n", ext, 0);
	html("[a]: /url (t (u) v)\n\n[a]\n", "<p><a href=\"/url\" title=\"t (u) v\">a</a></p>\n", ext, 0);
	html("[a]: /url (t) x\n", "<p>[a]: /url (t) x</p>\n", ext, 0);
	/* attributes without a title */
	html("[a]: /url {#id .c}  \n\n[a]\n", "<p><a href=\"/url\" id=\"id\" class=\"c\">a</a></p>\n", ext, 0);
	html("[a]: /url {#id} x\n", "<p>[a]: /url {#id} x</p>\n", ext, 0);
	html("[a]: /url {#id}\n", "<p>[a]: /url {#id}</p>\n", 0, 0);
	/* spaces at the end of the line */
	html("[a]: /url \"t\"   \n\n[a]\n", "<p><a href=\"/url\" title=\"t\">a</a></p>\n", 0, 0);
	html("[a]: /url \"t\" {#id}   \n\n[a]\n", "<p><a href=\"/url\" title=\"t\" id=\"id\">a</a></p>\n", ext, 0);
}

static void
test_blocks(void)
{
	html("# foo \\#\n", "<h1>foo #</h1>\n", 0, 0);
	html("# foo ##\n", "<h1>foo</h1>\n", 0, 0);
	html("# foo \\###\n", "<h1>foo ###</h1>\n", 0, 0);
	html("# foo \\### {#id}\n", "<h1 id=\"id\">foo ###</h1>\n", HOEDOWN_EXT_SPECIAL_ATTRIBUTE, 0);
}

int
main(void)
{
	test_extension_flags();
	test_header_ids();
	test_toc();
	test_attributes();
	test_references();
	test_blocks();

	if (failures) {
		printf("%d failed\n", failures);
		return 1;
	}
	printf("ok\n");
	return 0;
}
