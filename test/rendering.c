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
meta(const char *input, const char *expected, const char *expected_meta)
{
	render(hoedown_html_renderer_new(0, 0), input, expected, expected_meta,
		HOEDOWN_EXT_META_BLOCK, 0);
}

static void
smartypants(const char *input, const char *expected)
{
	size_t size = strlen(input);
	uint8_t *in = copy_input(input, size);
	hoedown_buffer *ob = hoedown_buffer_new(64);

	hoedown_html_smartypants(ob, in, size);
	check(input, ob, expected);

	hoedown_buffer_free(ob);
	free(in);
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
	/* but one that is used is */
	html("# a {#a}\n\n# a\n", "<h1 id=\"a\">a</h1>\n\n<h1 id=\"a-1\">a</h1>\n",
		HOEDOWN_EXT_SPECIAL_ATTRIBUTE, HOEDOWN_HTML_HEADER_ID);
	toc("# \xc3\xa9 {#\xc3\xa9}\n\n# \xc3\xa9\n",
		"<ul>\n<li>\n<a href=\"#\xc3\xa9\">\xc3\xa9</a>\n</li>\n<li>\n<a href=\"#%C3%A9-1\">\xc3\xa9</a>\n</li>\n</ul>\n");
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
	/* Images must render as they do in the body so generated ids stay aligned. */
	toc("# ![x](u)\n\n# xu\n",
		"<ul>\n<li>\n<a href=\"#\"><img src=\"u\" alt=\"x\"></a>\n</li>\n<li>\n<a href=\"#xu\">xu</a>\n</li>\n</ul>\n");
	/* image ids belong to the body only, other attributes to both */
	toc("# a ![x](u){#img .c} b\n",
		"<ul>\n<li>\n<a href=\"#a--b\">a <img src=\"u\" alt=\"x\" class=\"c\"> b</a>\n</li>\n</ul>\n");
	toc("# a ![x](u){ID=img width=1} b\n",
		"<ul>\n<li>\n<a href=\"#a--b\">a <img src=\"u\" alt=\"x\" width=\"1\"> b</a>\n</li>\n</ul>\n");
	html("# a ![x](u){#img} b\n", "<h1 id=\"a--b\">a <img src=\"u\" alt=\"x\" id=\"img\"> b</h1>\n",
		HOEDOWN_EXT_SPECIAL_ATTRIBUTE, HOEDOWN_HTML_HEADER_ID);
}

static void
test_toc_depth(void)
{
	const char *input = "## a\n\n# a\n";
	hoedown_renderer *renderer = hoedown_html_toc_renderer_new(1);

	/* headers that aren't listed only have an id if all headers do */
	render(renderer, input, "<ul>\n<li>\n<a href=\"#a\">a</a>\n</li>\n</ul>\n", NULL, 0, 0);

	renderer = hoedown_html_toc_renderer_new(1);
	((hoedown_html_renderer_state *)renderer->opaque)->flags = HOEDOWN_HTML_HEADER_ID;
	render(renderer, input, "<ul>\n<li>\n<a href=\"#a-1\">a</a>\n</li>\n</ul>\n", NULL, 0, 0);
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
	/* escaped braces */
	html("[a]: /url {#id\\}\n", "<p>[a]: /url {#id}</p>\n", ext, 0);
	html("[a]: /url (t) {#id\\}\n", "<p>[a]: /url (t) {#id}</p>\n", ext, 0);
	html("[a]: /url (t) \\{#id}\n", "<p>[a]: /url (t) {#id}</p>\n", ext, 0);
	/* the activation character is required, and not part of the attribute */
	render(hoedown_html_renderer_new(0, 0), "[a]: /url {:#id}\n\n[a]\n",
		"<p><a href=\"/url\" id=\"id\">a</a></p>\n", NULL, ext, ':');
	render(hoedown_html_renderer_new(0, 0), "[a]: /url \"t\" {:#id}\n\n[a]\n",
		"<p><a href=\"/url\" title=\"t\" id=\"id\">a</a></p>\n", NULL, ext, ':');
	render(hoedown_html_renderer_new(0, 0), "[a]: /url {#id}\n",
		"<p>[a]: /url {#id}</p>\n", NULL, ext, ':');
	/* spaces at the end of the line */
	html("[a]: /url \"t\"   \n\n[a]\n", "<p><a href=\"/url\" title=\"t\">a</a></p>\n", 0, 0);
	html("[a]: /url \"t\" {#id}   \n\n[a]\n", "<p><a href=\"/url\" title=\"t\" id=\"id\">a</a></p>\n", ext, 0);
}

static void
test_footnotes(void)
{
	const char *expected =
		"<p>a<sup id=\"fnref1\"><a href=\"#fn1\" rel=\"footnote\">1</a></sup>"
		" b<sup><a href=\"#fn1\" rel=\"footnote\">1</a></sup></p>\n\n"
		"<div class=\"footnotes\">\n<hr>\n<ol>\n\n<li id=\"fn1\">\n"
		"<p>note&nbsp;<a href=\"#fnref1\" rev=\"footnote\">&#8617;</a></p>\n"
		"</li>\n\n</ol>\n</div>\n";
	html("a[^1] b[^1]\n\n[^1]: note\n", expected, HOEDOWN_EXT_FOOTNOTES, 0);

	html("a[^1]\n\n[^1]: <P>note</P>\n",
		"<p>a<sup id=\"fnref1\"><a href=\"#fn1\" rel=\"footnote\">1</a></sup></p>\n\n"
		"<div class=\"footnotes\">\n<hr>\n<ol>\n\n<li id=\"fn1\">\n"
		"<P>note&nbsp;<a href=\"#fnref1\" rev=\"footnote\">&#8617;</a></P>\n"
		"</li>\n\n</ol>\n</div>\n", HOEDOWN_EXT_FOOTNOTES, 0);

	/* no paragraph to add the link to */
	html("a[^1]\n\n[^1]: ```\n    a\n    ```\n",
		"<p>a<sup id=\"fnref1\"><a href=\"#fn1\" rel=\"footnote\">1</a></sup></p>\n\n"
		"<div class=\"footnotes\">\n<hr>\n<ol>\n\n<li id=\"fn1\">\n"
		"<pre><code>a\n</code></pre>\n<p><a href=\"#fnref1\" rev=\"footnote\">&#8617;</a></p>\n"
		"</li>\n\n</ol>\n</div>\n", HOEDOWN_EXT_FOOTNOTES | HOEDOWN_EXT_FENCED_CODE, 0);

	/* </p> in a script doesn't end a paragraph */
	html("a[^1]\n\n[^1]: ``` script@x\n    a</p>\n    ```\n\n    b\n",
		"<p>a<sup id=\"fnref1\"><a href=\"#fn1\" rel=\"footnote\">1</a></sup></p>\n\n"
		"<div class=\"footnotes\">\n<hr>\n<ol>\n\n<li id=\"fn1\">\n"
		"<script type=\"x\">\na</p>\n</script>\n\n"
		"<p>b&nbsp;<a href=\"#fnref1\" rev=\"footnote\">&#8617;</a></p>\n"
		"</li>\n\n</ol>\n</div>\n", HOEDOWN_EXT_FOOTNOTES | HOEDOWN_EXT_FENCED_CODE,
		HOEDOWN_HTML_FENCED_CODE_SCRIPT);
}

static void
test_spans(void)
{
	html("^(abc\n", "<p>^(abc</p>\n", HOEDOWN_EXT_SUPERSCRIPT, 0);
	html("a^(b c) d\n", "<p>a<sup>b c</sup> d</p>\n", HOEDOWN_EXT_SUPERSCRIPT, 0);
	html("&; &#; &amp; &#65;\n", "<p>&amp;; &amp;#; &amp; &#65;</p>\n", 0, 0);
	/* no automatic links inside of a link */
	html("[a [b](x) www.y.zz](z)\n",
		"<p><a href=\"z\">a <a href=\"x\">b</a> www.y.zz</a></p>\n", HOEDOWN_EXT_AUTOLINK, 0);
	html("[a <http://q.r/s>](z)\n",
		"<p><a href=\"z\">a &lt;http://q.r/s&gt;</a></p>\n", 0, 0);
	html("<http://q.r/s>\n", "<p><a href=\"http://q.r/s\">http://q.r/s</a></p>\n", 0, 0);
	html("<MAILTO:a@b.c>\n", "<p><a href=\"MAILTO:a@b.c\">a@b.c</a></p>\n", 0, 0);
	/* a dot after an address, but not instead of one in it */
	html("a@b.com. c\n", "<p><a href=\"mailto:a@b.com\">a@b.com</a>. c</p>\n", HOEDOWN_EXT_AUTOLINK, 0);
	html("a@b. c\n", "<p>a@b. c</p>\n", HOEDOWN_EXT_AUTOLINK, 0);
	/* tags */
	html("a <? b *em* c\n", "<p>a &lt;? b <em>em</em> c</p>\n", HOEDOWN_EXT_SCRIPT_TAGS, 0);
	html("a <? b *em* ?> c\n", "<p>a <? b *em* ?> c</p>\n", HOEDOWN_EXT_SCRIPT_TAGS, 0);
	html("<img alt=\"a>*b*>\">\n", "<p><img alt=\"a>*b*>\"></p>\n", 0, 0);
	html("<b a=\"c>*d*\n", "<p><b a=\"c><em>d</em></p>\n", 0, 0);
	/* only math on its own is displayed as a block */
	html("*x* $$y$$\n", "<p><em>x</em> \\(y\\)</p>\n", HOEDOWN_EXT_MATH, 0);
	html("x $$y$$\n", "<p>x \\(y\\)</p>\n", HOEDOWN_EXT_MATH, 0);
	html("$$y$$\n", "<p>\\[y\\]</p>\n", HOEDOWN_EXT_MATH, 0);
	html("a\\\n", "<p>a\\</p>\n", 0, 0);
}

static void
test_blocks(void)
{
	html("# foo \\#\n", "<h1>foo #</h1>\n", 0, 0);
	html("# foo ##\n", "<h1>foo</h1>\n", 0, 0);
	html("# foo \\###\n", "<h1>foo ###</h1>\n", 0, 0);
	html("# foo \\### {#id}\n", "<h1 id=\"id\">foo ###</h1>\n", HOEDOWN_EXT_SPECIAL_ATTRIBUTE, 0);
	html("# {.a} text\n", "<h1>{.a} text</h1>\n", HOEDOWN_EXT_SPECIAL_ATTRIBUTE, 0);
	html("# {.a}\n", "<p># {.a}</p>\n", HOEDOWN_EXT_SPECIAL_ATTRIBUTE, 0);
	/* only hr is a self-closing block */
	html("<hri>\n\n<hr/>\n", "<p><hri></p>\n\n<hr/>\n", 0, 0);
	html("``` script@a {#id}\nb\n```\n", "<script type=\"a\" id=\"id\">\nb\n</script>\n",
		HOEDOWN_EXT_FENCED_CODE | HOEDOWN_EXT_SPECIAL_ATTRIBUTE, HOEDOWN_HTML_FENCED_CODE_SCRIPT);
	html("Term\n: Def\n\n- item\n",
		"<dl>\n<dt>Term</dt>\n<dd>Def</dd>\n</dl>\n\n<ul>\n<li>item</li>\n</ul>\n",
		HOEDOWN_EXT_DEFINITION_LISTS, 0);
	html("``` script@text/x\n```\n", "<script type=\"text/x\">\n</script>\n",
		HOEDOWN_EXT_FENCED_CODE, HOEDOWN_HTML_FENCED_CODE_SCRIPT);
	html("<!--c-->\r\n\r\ntext\r\n", "<p>&lt;!--c--&gt;</p>\n\n<p>text</p>\n", 0, HOEDOWN_HTML_ESCAPE);
}

static void
test_hard_wrap(void)
{
	html("c\nd\n", "<p>c<br>\nd</p>\n", 0, HOEDOWN_HTML_HARD_WRAP);
	html("a  \nb\n", "<p>a<br>\nb</p>\n", 0, HOEDOWN_HTML_HARD_WRAP);
	html("a  \nb\n", "<p>a<br/>\nb</p>\n", 0, HOEDOWN_HTML_HARD_WRAP | HOEDOWN_HTML_USE_XHTML);
	html("<a title=\"x > y\nz\">b\nc</a>\n", "<p><a title=\"x > y\nz\">b<br>\nc</a></p>\n", 0, HOEDOWN_HTML_HARD_WRAP);
	html("[a](/u 'x\ny')\nb\n", "<p><a href=\"/u\" title=\"x\ny\">a</a><br>\nb</p>\n",
		0, HOEDOWN_HTML_HARD_WRAP);
}

static void
test_meta_block(void)
{
	meta("<!--*\nabc\n*-->\nbody\n", "<p>body</p>\n", "abc\n");
	meta("<!--* abc *-->\nbody\n", "<p>body</p>\n", " abc\n");
	meta("<!--*\nabc\n*-->  \nbody\n", "<p>body</p>\n", "abc\n");
	meta("<!--*\r\nabc\r\n*-->\r\nbody\r\n", "<p>body</p>\n", "abc\n");
	meta("<!--*-->\nbody\n", "<p>body</p>\n", "");
	meta("<!-- a -->\nbody\n", "<!-- a -->\n\n<p>body</p>\n", "");
	/* the block isn't HTML output */
	render(hoedown_html_renderer_new(HOEDOWN_HTML_ESCAPE, 0), "<!--*\nabc\n*-->\nbody\n",
		"<p>body</p>\n", "abc\n", HOEDOWN_EXT_META_BLOCK, 0);
}

static void
test_smartypants(void)
{
	smartypants("\\", "\\");
	smartypants("a\\", "a\\");
	smartypants("1/4thx 3/4thsx 1/4th 1/4ths 3/4ths", "1/4thx 3/4thsx &frac14;th &frac14;ths &frac34;ths");
	smartypants("<!--x-->(c)", "<!--x-->&copy;");
	smartypants("<!--(c)-->", "<!--(c)-->");
	smartypants("<!--(c)", "<!--(c)");
	smartypants("<CODE>\"a\"</CODE>", "<CODE>\"a\"</CODE>");
	smartypants("<code><b title=\"</CODE>\">(c)</b></code>(c)", "<code><b title=\"</CODE>\">(c)</b></code>&copy;");
	smartypants("<code>a < b=\"</code>(c)\"", "<code>a < b=\"</code>&copy;&ldquo;");
	smartypants("<script>a<b=\"</script>(c)\"", "<script>a<b=\"</script>&copy;&ldquo;");
	smartypants("<code><script>var x = '<b title=\"';</script></code>(c)\"",
		"<code><script>var x = '<b title=\"';</script></code>&copy;&ldquo;");
	smartypants("<code><style>x:before { content: '<b title=\"'; }</style></code>(c)\"",
		"<code><style>x:before { content: '<b title=\"'; }</style></code>&copy;&ldquo;");
	smartypants("<code><!-- <b title=\" --></code>(c)\"",
		"<code><!-- <b title=\" --></code>&copy;&ldquo;");
	/* the contents of scripts and styles aren't comments or elements */
	smartypants("<script>var s = \"<style>\";</script>(c)", "<script>var s = \"<style>\";</script>&copy;");
	smartypants("<script>var s = \"<!--\";</script>(c)", "<script>var s = \"<!--\";</script>&copy;");
	smartypants("<style>a::after{content:\"<!--\"}</style>(c)", "<style>a::after{content:\"<!--\"}</style>&copy;");
	/* nor does an unclosed one hide the closing tag */
	smartypants("<code><!--</code>(c)", "<code><!--</code>&copy;");
	smartypants("<code><script></code>(c)", "<code><script></code>&copy;");
	smartypants("<code><style></code>(c)", "<code><style></code>&copy;");
	smartypants("<code><!--</code>(c)<code><!--</code>(c)", "<code><!--</code>&copy;<code><!--</code>&copy;");
	/* but one closed at the very end is still skipped */
	smartypants("<code><!-- </code>(c) -->", "<code><!-- </code>(c) -->");
	smartypants("<code><script></code>(c)</script>", "<code><script></code>(c)</script>");
	/* a '<' that doesn't start a tag doesn't hide the closing tag */
	smartypants("<code>a <b</code>(c)", "<code>a <b</code>&copy;");
	smartypants("<pre>if (a<b) x</pre>(c)", "<pre>if (a<b) x</pre>&copy;");
	smartypants("<b title=\"a>b(c)\">(c)</b>", "<b title=\"a>b(c)\">&copy;</b>");
	smartypants("<b title=\"a>(c)", "<b title=\"a>&copy;");
}

static void
test_lists(void)
{
	const unsigned int both = HOEDOWN_HTML_USE_TASK_LIST | HOEDOWN_HTML_USE_RADIO_LIST;

	html("* ( ) a\n\n* [x] b\n",
		"<ul>\n<li><p><input type=\"radio\" name=\"radio-list-00000001\"> a</p></li>\n"
		"<li><p><input checked=\"\" type=\"checkbox\"> b</p></li>\n</ul>\n", 0, both);
	html("* [ ] A{@paragraph .p}\n\n  B\n",
		"<ul>\n<li><p class=\"p\"><input type=\"checkbox\"> A</p>\n\n<p>B</p></li>\n</ul>\n",
		HOEDOWN_EXT_SPECIAL_ATTRIBUTE, HOEDOWN_HTML_USE_TASK_LIST);
	/* text that looks like the placeholder of the group name */
	html("* ( ) radio-list-00000000\n",
		"<ul>\n<li><input type=\"radio\" name=\"radio-list-00000001\"> radio-list-00000000</li>\n</ul>\n",
		0, HOEDOWN_HTML_USE_RADIO_LIST);
}

#define TABLE(attr, h1, h2, d1, d2) \
	"<table" attr ">\n<thead>\n<tr>\n<th>" h1 "</th>\n<th>" h2 "</th>\n</tr>\n</thead>\n\n" \
	"<tbody>\n<tr>\n<td>" d1 "</td>\n<td>" d2 "</td>\n</tr>\n</tbody>\n</table>\n"

static void
test_tables(void)
{
	const unsigned int multi = HOEDOWN_EXT_TABLES | HOEDOWN_EXT_MULTILINE_TABLES;
	const unsigned int attr = HOEDOWN_EXT_TABLES | HOEDOWN_EXT_SPECIAL_ATTRIBUTE;

	/* spaces at the end of a line */
	html("| a | b |\n: c : d :   \n--- | ---\n| 1 | 2 |\n", TABLE("", "a\nc", "b\nd", "1", "2"), multi, 0);
	html("| a | b |\n--- | ---\n| 1 | 2 |   \n: 3 : 4 :\n", TABLE("", "a", "b", "1\n3", "2\n4"), multi, 0);
	html("| a | b |\n--- | ---\n| 1 | 2 |\n: 3 : 4 :   \n", TABLE("", "a", "b", "1\n3", "2\n4"), multi, 0);
	/* indented tables */
	html("  | a | b\n  | --- | ---\n  | 1 | 2\n", TABLE("", "a", "b", "1", "2"), HOEDOWN_EXT_TABLES, 0);
	html("| a | b\n| --- | ---\n  | 1 | 2\n", TABLE("", "a", "b", "1", "2"), HOEDOWN_EXT_TABLES, 0);
	/* this pipe follows an empty cell */
	html("   | b\n---|---\n   | 2\n", TABLE("", "", "b", "", "2"), HOEDOWN_EXT_TABLES, 0);
	/* the only pipe of a row is a leading one */
	html("| a |\n| --- |\n |\n: b\n",
		"<table>\n<thead>\n<tr>\n<th>a</th>\n</tr>\n</thead>\n\n<tbody>\n<tr>\n<td>\nb</td>\n</tr>\n</tbody>\n</table>\n",
		multi, 0);
	/* the attribute isn't part of the cells */
	html("a | b{.cls}\n--- | ---\n1 | 2\n", TABLE(" class=\"cls\"", "a", "b", "1", "2"), attr, 0);
	html("a | b {#id x=\"a|b\"}\n--- | ---\n1 | 2\n", TABLE(" id=\"id\" x=\"a|b\"", "a", "b", "1", "2"), attr, 0);
	html("a | b | {}\n--- | ---\n1 | 2\n", TABLE("", "a", "b", "1", "2"), attr, 0);
	html("a | b | {.c}\n--- | ---\n1 | 2\n", TABLE(" class=\"c\"", "a", "b", "1", "2"), attr, 0);
}

static hoedown_document *context_document;

static void
hrule_char(hoedown_buffer *ob, const hoedown_renderer_data *data)
{
	(void)data;
	hoedown_buffer_putc(ob, hoedown_document_hrule_char(context_document));
}

static void
header_type(hoedown_buffer *ob, const hoedown_buffer *content, const hoedown_buffer *attr, int level, const hoedown_renderer_data *data)
{
	(void)content; (void)attr; (void)level; (void)data;
	hoedown_buffer_putc(ob, hoedown_document_header_type(context_document) == HOEDOWN_HEADER_ATX ? 'A' : '?');
}

static void
item_char(hoedown_buffer *ob, const hoedown_buffer *content, const hoedown_buffer *attr, hoedown_list_flags *flags, const hoedown_renderer_data *data)
{
	uint8_t c = hoedown_document_ul_item_char(context_document);
	(void)content; (void)attr; (void)flags; (void)data;
	hoedown_buffer_putc(ob, c ? c : '0');
}

static void
list_content(hoedown_buffer *ob, const hoedown_buffer *content, const hoedown_buffer *attr, hoedown_list_flags flags, const hoedown_renderer_data *data)
{
	(void)attr; (void)flags; (void)data;
	hoedown_buffer_put(ob, content->data, content->size);
}

static void
test_context(void)
{
	const char *input = "* * *   \n\n  - - -\n\n___\n\n## ##\n\n# a\n\n1. a\n\ntext\n\n+ a\n";
	hoedown_renderer *renderer = hoedown_html_renderer_new(0, 0);
	hoedown_buffer *ob = hoedown_buffer_new(64);

	renderer->hrule = hrule_char;
	renderer->header = header_type;
	renderer->listitem = item_char;
	renderer->list = list_content;
	renderer->paragraph = NULL;
	context_document = hoedown_document_new(renderer, 0, 16, 0, NULL, NULL);
	hoedown_document_render(context_document, ob, (const uint8_t *)input, strlen(input));
	check(input, ob, "*-_AA0+");

	hoedown_document_free(context_document);
	hoedown_buffer_free(ob);
	hoedown_html_renderer_free(renderer);
}

int
main(void)
{
	test_extension_flags();
	test_header_ids();
	test_toc();
	test_toc_depth();
	test_attributes();
	test_references();
	test_footnotes();
	test_spans();
	test_blocks();
	test_hard_wrap();
	test_meta_block();
	test_smartypants();
	test_lists();
	test_tables();
	test_context();

	if (failures) {
		printf("%d failed\n", failures);
		return 1;
	}
	printf("ok\n");
	return 0;
}
