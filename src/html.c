#include "html.h"

#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <ctype.h>

#include "escape.h"
#include "hash.h"

#ifdef _MSC_VER
#define strncasecmp    _strnicmp
#endif

#define USE_XHTML(opt) (opt->flags & HOEDOWN_HTML_USE_XHTML)
#define USE_TASK_LIST(opt) (opt->flags & HOEDOWN_HTML_USE_TASK_LIST)
#define USE_RADIO_LIST(opt) (opt->flags & HOEDOWN_HTML_USE_RADIO_LIST)

#define RADIO_NAME_PREFIX "radio-list-"
/* The quotes are escaped in text, so this only matches generated inputs. */
#define RADIO_INPUT_PREFIX "type=\"radio\" name=\"" RADIO_NAME_PREFIX
#define RADIO_INPUT_THUNK RADIO_INPUT_PREFIX "00000000\""
#define RADIO_INPUT_THUNK_LEN (sizeof(RADIO_INPUT_THUNK) - 1)

hoedown_html_tag
hoedown_html_is_tag(const uint8_t *data, size_t size, const char *tagname)
{
	size_t i;
	int closed = 0;

	if (size < 3 || data[0] != '<')
		return HOEDOWN_HTML_TAG_NONE;

	i = 1;

	if (data[i] == '/') {
		closed = 1;
		i++;
	}

	for (; i < size; ++i, ++tagname) {
		if (*tagname == 0)
			break;

		if (tolower(data[i]) != tolower((uint8_t)*tagname))
			return HOEDOWN_HTML_TAG_NONE;
	}

	if (i == size)
		return HOEDOWN_HTML_TAG_NONE;

	if (isspace(data[i]) || data[i] == '>')
		return closed ? HOEDOWN_HTML_TAG_CLOSE : HOEDOWN_HTML_TAG_OPEN;

	return HOEDOWN_HTML_TAG_NONE;
}

static void escape_html(hoedown_buffer *ob, const uint8_t *source, size_t length)
{
	hoedown_escape_html(ob, source, length, 0);
}

static void escape_href(hoedown_buffer *ob, const uint8_t *source, size_t length)
{
	hoedown_escape_href(ob, source, length);
}

/********************
 * GENERIC RENDERER *
 ********************/
typedef enum {
	ATTRIBUTE_NONE,	/* no attributes left */
	ATTRIBUTE_ID,	/* #id or id=val */
	ATTRIBUTE_CLASS,	/* .cls or class=val */
	ATTRIBUTE_OTHER	/* key=val */
} attribute_type;

/* next_attribute • scans the next attribute with a value, starting at *pos.
 * key and val point into buf; key is only set for ATTRIBUTE_OTHER. */
static attribute_type
next_attribute(const uint8_t *buf, size_t size, size_t *pos, hoedown_buffer *key, hoedown_buffer *val)
{
	/* i keeps track of how much we've parsed so far. */
	size_t i = *pos;

	while (i < size) {
		/* An attribute can come in a variety of shapes:
		 * - #id, where "id" is a sequence of non-space characters
		 * - .cls, where  "cls" is a sequence of non-space characters
		 * - key=val, where "key" and "val" are sequences of non-space characters
		 * - key="quoted val", where "quoted val" may not contain a quote.
		 * We look for each case and set the key and val variables. We ignore text
		 * that does not match the patterns above (e.g., single words).
		 * */
		attribute_type type = ATTRIBUTE_OTHER;
		size_t key_start = 0, key_end = 0, val_start = 0, val_end = 0;

		/* Skip to the first non-space character */
		for (; i < size && buf[i] == ' '; ++i) {}
		if (i >= size) break;

		if (buf[i] == '#') {
			/* #id */
			type = ATTRIBUTE_ID;
			++i;
		} else if (buf[i] == '.') {
			/* .cls */
			type = ATTRIBUTE_CLASS;
			++i;
		}
		if (type != ATTRIBUTE_OTHER) {
			val_start = i;
			for (val_end = val_start; val_end < size && buf[val_end] != ' '; ++val_end) {}
			i = val_end;
		} else {
			/* key=... */
			key_start = i;
			for (key_end = key_start; key_end < size && buf[key_end] != ' ' && buf[key_end] != '='; ++key_end) {}
			i = key_end;
			if (i >= size) break;
			++i;
			if (buf[key_end] != '=') continue;
			if (key_end - key_start == 2 && strncasecmp((char *)buf + key_start, "id", 2) == 0) {
				type = ATTRIBUTE_ID;
			} else if (key_end - key_start == 5 && strncasecmp((char *)buf + key_start, "class", 5) == 0) {
				type = ATTRIBUTE_CLASS;
			}

			val_start = i;
			if (val_start < size && (buf[val_start] == '"' || buf[val_start] == '\'')) {
				/* key="quoted val" */
				val_start += 1;
				for (val_end = val_start; val_end < size && buf[val_end] != buf[val_start - 1]; ++val_end) {}
				i = val_end;
				if (i >= size) break;
				++i;
			} else {
				/* key=val */
				for (val_end = val_start; val_end < size && buf[val_end] != ' '; ++val_end) {}
				i = val_end;
			}
		}

		if (type == ATTRIBUTE_OTHER ? key_end == key_start : val_end == val_start)
			continue;

		key->data = (uint8_t *)buf + key_start;
		key->size = key_end - key_start;
		val->data = (uint8_t *)buf + val_start;
		val->size = val_end - val_start;
		*pos = i;
		return type;
	}

	*pos = size;
	return ATTRIBUTE_NONE;
}

static int
put_attributes(struct hoedown_buffer *ob, const uint8_t *buf, const size_t size, hoedown_buffer *class, int skip_id, const hoedown_renderer_data *data)
{
	hoedown_buffer key = { 0, 0, 0, 0, NULL, NULL, NULL };
	hoedown_buffer val = { 0, 0, 0, 0, NULL, NULL, NULL };
	attribute_type type;
	size_t i = 0;
	int rendered_id = skip_id;
	int must_free_class = 0;

	while ((type = next_attribute(buf, size, &i, &key, &val)) != ATTRIBUTE_NONE) {
		if (type == ATTRIBUTE_ID) {
			if (rendered_id) continue;
			rendered_id = 1;
			HOEDOWN_BUFPUTSL(ob, " id=\"");
			escape_html(ob, val.data, val.size);
			hoedown_buffer_putc(ob, '"');
		} else if (type == ATTRIBUTE_CLASS) {
			if (!class) {
				class = hoedown_buffer_new(size);
				must_free_class = 1;
			}
			escape_html(class, val.data, val.size);
			hoedown_buffer_putc(class, ' ');
		} else {
			hoedown_buffer_putc(ob, ' ');
			escape_html(ob, key.data, key.size);
			HOEDOWN_BUFPUTSL(ob, "=\"");
			escape_html(ob, val.data, val.size);
			hoedown_buffer_putc(ob, '"');
		}
	}

	if (class) {
		if (class->size > 0) {
			HOEDOWN_BUFPUTSL(ob, " class=\"");
			hoedown_buffer_put(ob, class->data, class->size-1);
			hoedown_buffer_putc(ob, '"');
		}
		if (must_free_class) {
			hoedown_buffer_free(class);
		}
	}
	return 1;
}

static int
rndr_attributes(struct hoedown_buffer *ob, const uint8_t *buf, const size_t size, hoedown_buffer *class, const hoedown_renderer_data *data)
{
	return put_attributes(ob, buf, size, class, 0, data);
}

/* attribute_id • finds the id in an attribute block, returns 0 if there is none */
static int
attribute_id(const hoedown_buffer *attr, hoedown_buffer *id)
{
	hoedown_buffer key = { 0, 0, 0, 0, NULL, NULL, NULL };
	attribute_type type;
	size_t i = 0;

	if (!attr)
		return 0;

	while ((type = next_attribute(attr->data, attr->size, &i, &key, id)) != ATTRIBUTE_NONE) {
		if (type == ATTRIBUTE_ID)
			return 1;
	}
	id->size = 0;
	return 0;
}

static int
rndr_autolink(hoedown_buffer *ob, const hoedown_buffer *link, hoedown_autolink_type type, const hoedown_renderer_data *data)
{
	hoedown_html_renderer_state *state = data->opaque;

	if (!link || !link->size)
		return 0;

	HOEDOWN_BUFPUTSL(ob, "<a href=\"");
	if (type == HOEDOWN_AUTOLINK_EMAIL)
		HOEDOWN_BUFPUTSL(ob, "mailto:");
	escape_href(ob, link->data, link->size);

	if (state->link_attributes) {
		hoedown_buffer_putc(ob, '\"');
		state->link_attributes(ob, link, data);
		hoedown_buffer_putc(ob, '>');
	} else {
		HOEDOWN_BUFPUTSL(ob, "\">");
	}

	/*
	 * Pretty printing: if we get an email address as
	 * an actual URI, e.g. `mailto:foo@bar.com`, we don't
	 * want to print the `mailto:` prefix
	 */
	if (link->size >= 7 && strncasecmp((char *)link->data, "mailto:", 7) == 0) {
		escape_html(ob, link->data + 7, link->size - 7);
	} else {
		escape_html(ob, link->data, link->size);
	}

	HOEDOWN_BUFPUTSL(ob, "</a>");

	return 1;
}

static void
rndr_blockcode(hoedown_buffer *ob, const hoedown_buffer *text, const hoedown_buffer *lang, const hoedown_buffer *attr, const hoedown_renderer_data *data)
{
	if (ob->size) hoedown_buffer_putc(ob, '\n');

	if (lang) {
		hoedown_html_renderer_state *state = data->opaque;
		if ((state->flags & HOEDOWN_HTML_FENCED_CODE_SCRIPT) &&
		    lang->size > 7 && memcmp(lang->data, "script@", 7) == 0) {
			HOEDOWN_BUFPUTSL(ob, "<script type=\"");
			escape_html(ob, lang->data + 7, lang->size - 7);
			hoedown_buffer_putc(ob, '"');
			if (attr && attr->size)
				rndr_attributes(ob, attr->data, attr->size, NULL, data);
			HOEDOWN_BUFPUTSL(ob, ">\n");
			if (text) hoedown_buffer_put(ob, text->data, text->size);
			HOEDOWN_BUFPUTSL(ob, "</script>\n");
			return;
		}
		HOEDOWN_BUFPUTSL(ob, "<pre><code");
		if (attr && attr->size) {
			hoedown_buffer *lang_class = hoedown_buffer_new(lang->size + 9);
			if (lang->size) {
				HOEDOWN_BUFPUTSL(lang_class, "language-");
				escape_html(lang_class, lang->data, lang->size);
				if (lang_class->data[lang_class->size-1] != ' ') {
					hoedown_buffer_putc(lang_class, ' ');
				}
			}
			rndr_attributes(ob, attr->data, attr->size, lang_class, data);
			hoedown_buffer_free(lang_class);
		} else {
			HOEDOWN_BUFPUTSL(ob, " class=\"language-");
			escape_html(ob, lang->data, lang->size);
			hoedown_buffer_putc(ob, '"');
		}
		hoedown_buffer_putc(ob, '>');
	} else if (attr && attr->size) {
		HOEDOWN_BUFPUTSL(ob, "<pre><code");
		rndr_attributes(ob, attr->data, attr->size, NULL, data);
		hoedown_buffer_putc(ob, '>');
	} else {
		HOEDOWN_BUFPUTSL(ob, "<pre><code>");
	}

	if (text)
		escape_html(ob, text->data, text->size);

	HOEDOWN_BUFPUTSL(ob, "</code></pre>\n");
}

static void
rndr_blockquote(hoedown_buffer *ob, const hoedown_buffer *content, const hoedown_renderer_data *data)
{
	if (ob->size) hoedown_buffer_putc(ob, '\n');
	HOEDOWN_BUFPUTSL(ob, "<blockquote>\n");
	if (content) hoedown_buffer_put(ob, content->data, content->size);
	HOEDOWN_BUFPUTSL(ob, "</blockquote>\n");
}

static int
rndr_codespan(hoedown_buffer *ob, const hoedown_buffer *text, const hoedown_buffer *attr, const hoedown_renderer_data *data)
{
	HOEDOWN_BUFPUTSL(ob, "<code");
	if (attr && attr->size) {
		rndr_attributes(ob, attr->data, attr->size, NULL, data);
	}
	hoedown_buffer_putc(ob, '>');
	if (text) escape_html(ob, text->data, text->size);
	HOEDOWN_BUFPUTSL(ob, "</code>");
	return 1;
}

static int
rndr_strikethrough(hoedown_buffer *ob, const hoedown_buffer *content, const hoedown_renderer_data *data)
{
	if (!content || !content->size)
		return 0;

	HOEDOWN_BUFPUTSL(ob, "<del>");
	hoedown_buffer_put(ob, content->data, content->size);
	HOEDOWN_BUFPUTSL(ob, "</del>");
	return 1;
}

static int
rndr_double_emphasis(hoedown_buffer *ob, const hoedown_buffer *content, const hoedown_renderer_data *data)
{
	if (!content || !content->size)
		return 0;

	HOEDOWN_BUFPUTSL(ob, "<strong>");
	hoedown_buffer_put(ob, content->data, content->size);
	HOEDOWN_BUFPUTSL(ob, "</strong>");

	return 1;
}

static int
rndr_emphasis(hoedown_buffer *ob, const hoedown_buffer *content, const hoedown_renderer_data *data)
{
	if (!content || !content->size) return 0;
	HOEDOWN_BUFPUTSL(ob, "<em>");
	if (content) hoedown_buffer_put(ob, content->data, content->size);
	HOEDOWN_BUFPUTSL(ob, "</em>");
	return 1;
}

static int
rndr_underline(hoedown_buffer *ob, const hoedown_buffer *content, const hoedown_renderer_data *data)
{
	if (!content || !content->size)
		return 0;

	HOEDOWN_BUFPUTSL(ob, "<u>");
	hoedown_buffer_put(ob, content->data, content->size);
	HOEDOWN_BUFPUTSL(ob, "</u>");

	return 1;
}

static int
rndr_highlight(hoedown_buffer *ob, const hoedown_buffer *content, const hoedown_renderer_data *data)
{
	if (!content || !content->size)
		return 0;

	HOEDOWN_BUFPUTSL(ob, "<mark>");
	hoedown_buffer_put(ob, content->data, content->size);
	HOEDOWN_BUFPUTSL(ob, "</mark>");

	return 1;
}

static int
rndr_quote(hoedown_buffer *ob, const hoedown_buffer *content, const hoedown_renderer_data *data)
{
	if (!content || !content->size)
		return 0;

	HOEDOWN_BUFPUTSL(ob, "<q>");
	hoedown_buffer_put(ob, content->data, content->size);
	HOEDOWN_BUFPUTSL(ob, "</q>");

	return 1;
}

static int
rndr_linebreak(hoedown_buffer *ob, const hoedown_renderer_data *data)
{
	hoedown_html_renderer_state *state = data->opaque;
	hoedown_buffer_puts(ob, USE_XHTML(state) ? "<br/>\n" : "<br>\n");
	return 1;
}

/* use_header_id • makes generated ids skip this one */
static void
use_header_id(const uint8_t *id, size_t length, const hoedown_renderer_data *data)
{
	hoedown_html_renderer_state *state = data->opaque;
	hoedown_hash *hash = state->hash.header_id;
	size_t *count;

	if (!hash || hoedown_hash_find(hash, (char *)id, length))
		return;

	/* the last number that was added to this id */
	count = (size_t *)malloc(sizeof(size_t));
	if (count) {
		*count = 0;
		if (hoedown_hash_add(hash, (char *)id, length, (void *)count, free) != 0)
			free(count);
	}
}

static void
rndr_header_id(hoedown_buffer *ob, const uint8_t *source, size_t length, const hoedown_renderer_data *data)
{
	size_t i = 0, start = ob->size;
	hoedown_html_renderer_state *state = data->opaque;
	hoedown_hash *hash = state->hash.header_id;

	while (i < length) {
		if (isalnum(source[i])) {
			hoedown_buffer_putc(ob, tolower(source[i]));
		} else if (source[i] == ' ') {
			hoedown_buffer_putc(ob, '-');
		} else if (source[i] == '-' || source[i] == '_') {
			hoedown_buffer_putc(ob, source[i]);
		} else if (!isascii(source[i])) {
			hoedown_buffer_putc(ob, source[i]);
		} else if (source[i] == '&') {
			while (i < length && source[i] != ';') {
				++i;
			}
		} else if (source[i] == '<') {
			while (i < length && source[i] != '>') {
				++i;
			}
		}
		++i;
	}

	if (hash) {
		size_t *count, len = ob->size - start;

		count = hoedown_hash_find(hash, (char *)ob->data + start, len);
		if (count) {
			/* the id is taken, use the next free suffix */
			do {
				ob->size = start + len;
				hoedown_buffer_printf(ob, "-%lu", (unsigned long)++(*count));
			} while (hoedown_hash_find(hash, (char *)ob->data + start, ob->size - start));
		}

		use_header_id(ob->data + start, ob->size - start, data);
	}
}

static void
rndr_header(hoedown_buffer *ob, const hoedown_buffer *content, const hoedown_buffer *attr, int level, const hoedown_renderer_data *data)
{
	hoedown_html_renderer_state *state = data->opaque;

	if (ob->size)
		hoedown_buffer_putc(ob, '\n');

	hoedown_buffer explicit_id = { 0, 0, 0, 0, NULL, NULL, NULL };
	hoedown_buffer *merged_attr = hoedown_buffer_new(sizeof(hoedown_buffer));

	if (attr && attr->size) {
		hoedown_buffer_put(merged_attr, attr->data, attr->size);
	}
	if (attribute_id(attr, &explicit_id)) {
		use_header_id(explicit_id.data, explicit_id.size, data);
	} else if (content && content->size && ((state->flags & HOEDOWN_HTML_HEADER_ID) || (level <= state->toc_data.nesting_level))) {
		hoedown_buffer_puts(merged_attr, " #");
		rndr_header_id(merged_attr, content->data, content->size, data);
	}

	if (merged_attr && merged_attr->size) {
		hoedown_buffer_printf(ob, "<h%d", level);
		rndr_attributes(ob, merged_attr->data, merged_attr->size, NULL, data);
		hoedown_buffer_putc(ob, '>');
	} else {
		hoedown_buffer_printf(ob, "<h%d>", level);
	}

	hoedown_buffer_free(merged_attr);

	if (content) hoedown_buffer_put(ob, content->data, content->size);
	hoedown_buffer_printf(ob, "</h%d>\n", level);
}

static int
rndr_link(hoedown_buffer *ob, const hoedown_buffer *content, const hoedown_buffer *link, const hoedown_buffer *title, const hoedown_buffer *attr, const hoedown_renderer_data *data)
{
	hoedown_html_renderer_state *state = data->opaque;

	HOEDOWN_BUFPUTSL(ob, "<a href=\"");

	if (link && link->size) {
		escape_href(ob, link->data, link->size);
	}

	if (title && title->size) {
		HOEDOWN_BUFPUTSL(ob, "\" title=\"");
		escape_html(ob, title->data, title->size);
	}

	hoedown_buffer_putc(ob, '"');
	if (state->link_attributes) {
		state->link_attributes(ob, link, data);
	}
	if (attr && attr->size) {
		rndr_attributes(ob, attr->data, attr->size, NULL, data);
	}
	hoedown_buffer_putc(ob, '>');

	if (content && content->size) hoedown_buffer_put(ob, content->data, content->size);
	HOEDOWN_BUFPUTSL(ob, "</a>");
	return 1;
}

static void
buffer_copy_with_replace(hoedown_buffer *dest, const hoedown_buffer *src, const char *search_str, hoedown_buffer *replace)
{
	const uint8_t *src_cur = src->data;
	const uint8_t *src_end = src->data + src->size;
	const char *search_end = search_str + replace->size;

	while (src_cur < src_end) {
		const char *search_ptr = search_str;
		const uint8_t *scan_ptr = src_cur;
		while (search_ptr < search_end && *search_ptr == *scan_ptr) {
			search_ptr++;
			scan_ptr++;
		}
		if (search_ptr == search_end) {
			hoedown_buffer_put(dest, replace->data, replace->size);
			src_cur += replace->size;
		} else {
			hoedown_buffer_putc(dest, *src_cur);
			src_cur++;
		}
	}
}

static void
rndr_list(hoedown_buffer *ob, const hoedown_buffer *content, const hoedown_buffer *attr, hoedown_list_flags flags, const hoedown_renderer_data *data)
{
        hoedown_html_renderer_state *state = data->opaque;

	if (ob->size) hoedown_buffer_putc(ob, '\n');

	if (flags & HOEDOWN_LIST_ORDERED) {
		HOEDOWN_BUFPUTSL(ob, "<ol");
	} else if (flags & HOEDOWN_LIST_DEFINITION) {
		HOEDOWN_BUFPUTSL(ob, "<dl");
	} else {
		HOEDOWN_BUFPUTSL(ob, "<ul");
	}
	if (attr && attr->size) {
		rndr_attributes(ob, attr->data, attr->size, NULL, data);
	}

	HOEDOWN_BUFPUTSL(ob, ">\n");

	if (content) {
		if (flags & HOEDOWN_LI_RADIO) {
			// Rewrite the content to fill in any list ids
			state->cur_list_id++;
			hoedown_buffer *replace = hoedown_buffer_new(RADIO_INPUT_THUNK_LEN);
			hoedown_buffer_printf(replace, "%s%08x\"", RADIO_INPUT_PREFIX, state->cur_list_id);
			buffer_copy_with_replace(ob, content, RADIO_INPUT_THUNK, replace);
			hoedown_buffer_free(replace);
		} else {
			hoedown_buffer_put(ob, content->data, content->size);
		}
        }

	if (flags & HOEDOWN_LIST_ORDERED) {
		HOEDOWN_BUFPUTSL(ob, "</ol>\n");
	} else if (flags & HOEDOWN_LIST_DEFINITION) {
		HOEDOWN_BUFPUTSL(ob, "</dl>\n");
	} else {
		HOEDOWN_BUFPUTSL(ob, "</ul>\n");
	}
}

static void
rndr_listitem(hoedown_buffer *ob, const hoedown_buffer *content, const hoedown_buffer *attr, hoedown_list_flags *flags, const hoedown_renderer_data *data)
{
	if (content) {
		hoedown_html_renderer_state *state = data->opaque;
		size_t prefix = 0;
		size_t size = content->size;
		int is_li_tag = 0;
		while (size && content->data[size - 1] == '\n')
			size--;

		if (*flags & HOEDOWN_LI_DD) {
			HOEDOWN_BUFPUTSL(ob, "<dd");
		} else  if (*flags & HOEDOWN_LI_DT) {
			HOEDOWN_BUFPUTSL(ob, "<dt");
		} else {
			HOEDOWN_BUFPUTSL(ob, "<li");
			is_li_tag = 1;
		}

		if (attr && attr->size) {
			rndr_attributes(ob, attr->data, attr->size, NULL, data);
		}
		hoedown_buffer_putc(ob, '>');

		/* Block list items are wrapped in <p> tags, which can have attributes.
		 * Output the opening tag now, then check for a task or radio list. */
		if ((USE_TASK_LIST(state) || USE_RADIO_LIST(state)) && is_li_tag &&
			(*flags & HOEDOWN_LI_BLOCK) &&
			hoedown_html_is_tag(content->data, size, "p") == HOEDOWN_HTML_TAG_OPEN) {
			while (prefix < size && content->data[prefix] != '>')
				prefix++;
			if (prefix < size)
				prefix++;
			hoedown_buffer_put(ob, content->data, prefix);
		}

		if (USE_TASK_LIST(state) && is_li_tag && size >= 3) {
			if (size >= prefix + 3) {
				if (strncmp((char *)content->data + prefix, "[ ]", 3) == 0) {
					HOEDOWN_BUFPUTSL(ob, "<input type=\"checkbox\"");
					hoedown_buffer_puts(ob, USE_XHTML(state) ? "/>" : ">");
					prefix += 3;
					*flags |= HOEDOWN_LI_TASK;
				} else if (strncasecmp((char *)content->data + prefix, "[x]", 3) == 0) {
					HOEDOWN_BUFPUTSL(ob, "<input checked=\"\" type=\"checkbox\"");
					hoedown_buffer_puts(ob, USE_XHTML(state) ? "/>" : ">");
					prefix += 3;
					*flags |= HOEDOWN_LI_TASK;
				}
			}
		}
		if (USE_RADIO_LIST(state) && is_li_tag && size >= 3) {
			if (size >= prefix + 3) {
				if (strncmp((char *)content->data + prefix, "( )", 3) == 0) {
					HOEDOWN_BUFPUTSL(ob, "<input " RADIO_INPUT_THUNK);
					hoedown_buffer_puts(ob, USE_XHTML(state) ? "/>" : ">");
					prefix += 3;
					*flags |= HOEDOWN_LI_RADIO;
				} else if (strncasecmp((char *)content->data + prefix, "(x)", 3) == 0) {
					HOEDOWN_BUFPUTSL(ob, "<input checked=\"\" " RADIO_INPUT_THUNK);
					hoedown_buffer_puts(ob, USE_XHTML(state) ? "/>" : ">");
					prefix += 3;
					*flags |= HOEDOWN_LI_RADIO;
				}
			}
		}

		hoedown_buffer_put(ob, content->data+prefix, size-prefix);
	} else {
		if (*flags & HOEDOWN_LI_DD) {
			HOEDOWN_BUFPUTSL(ob, "<dd>");
		} else if (*flags & HOEDOWN_LI_DT) {
			HOEDOWN_BUFPUTSL(ob, "<dt>");
		} else {
			HOEDOWN_BUFPUTSL(ob, "<li>");
		}
	}
	if (*flags & HOEDOWN_LI_DD) {
		HOEDOWN_BUFPUTSL(ob, "</dd>\n");
	} else if (*flags & HOEDOWN_LI_DT) {
		HOEDOWN_BUFPUTSL(ob, "</dt>\n");
	} else {
		HOEDOWN_BUFPUTSL(ob, "</li>\n");
	}
}

/* ends_with_linebreak • whether the last thing written is a <br> tag */
static int
ends_with_linebreak(const hoedown_buffer *ob)
{
	return (ob->size >= 4 && memcmp(ob->data + ob->size - 4, "<br>", 4) == 0) ||
		(ob->size >= 5 && memcmp(ob->data + ob->size - 5, "<br/>", 5) == 0);
}

static void
rndr_paragraph(hoedown_buffer *ob, const hoedown_buffer *content, const hoedown_buffer *attr, const hoedown_renderer_data *data)
{
	hoedown_html_renderer_state *state = data->opaque;
	size_t i = 0;

	if (ob->size) hoedown_buffer_putc(ob, '\n');

	if (!content || !content->size)
		return;

	while (i < content->size && isspace(content->data[i])) i++;

	if (i == content->size)
		return;

	HOEDOWN_BUFPUTSL(ob, "<p");

	if (attr && attr->size) {
		rndr_attributes(ob, attr->data, attr->size, NULL, data);
	}

	HOEDOWN_BUFPUTSL(ob, ">");

	if (state->flags & HOEDOWN_HTML_HARD_WRAP) {
		size_t org;
		int in_tag = 0;
		while (i < content->size) {
			org = i;
			while (i < content->size && content->data[i] != '\n') {
				if (content->data[i] == '<') in_tag = 1;
				else if (content->data[i] == '>') in_tag = 0;
				else if (in_tag && content->data[i - 1] == '=' &&
					(content->data[i] == '"' || content->data[i] == '\'')) {
					/* a quoted attribute value may contain '>' */
					const uint8_t *quote = memchr(content->data + i + 1, content->data[i], content->size - i - 1);
					if (quote)
						i = quote - content->data;
				}
				i++;
			}

			if (i > org)
				hoedown_buffer_put(ob, content->data + org, i - org);

			/*
			 * do not insert a line break if this newline
			 * is the last character on the paragraph
			 */
			if (i >= content->size - 1)
				break;

			/* the newline may belong to an attribute value, or to a line
			 * break that has already been rendered */
			if (in_tag || ends_with_linebreak(ob))
				hoedown_buffer_putc(ob, '\n');
			else
				rndr_linebreak(ob, data);
			i++;
		}
	} else if (state->flags & HOEDOWN_HTML_LINE_CONTINUE) {
		size_t org;
		while (i < content->size) {
			org = i;
			while (i < content->size && content->data[i] != '\n') {
				++i;
			}
			if (i > org) {
				hoedown_buffer_put(ob, content->data + org, i - org);
			}

			if (i >= content->size - 1) {
				break;
			}

			if (content->data[i] == '\n' &&
				(isascii(content->data[i-1]) || isascii(content->data[i+1]))) {
				if (i < 5 ||
					strncmp((char *)content->data+i-5, "<br/>", 5) != 0 ||
					strncmp((char *)content->data+i-4, "<br>", 4) != 0) {
					HOEDOWN_BUFPUTSL(ob, " ");
				}
			}
			++i;
		}
	} else {
		hoedown_buffer_put(ob, content->data + i, content->size - i);
	}
	HOEDOWN_BUFPUTSL(ob, "</p>\n");
}

static void
rndr_raw_block(hoedown_buffer *ob, const hoedown_buffer *text, const hoedown_renderer_data *data)
{
	size_t org, sz;

	if (!text)
		return;

	/* FIXME: Do we *really* need to trim the HTML? How does that make a difference? */
	sz = text->size;
	while (sz > 0 && text->data[sz - 1] == '\n')
		sz--;

	org = 0;
	while (org < sz && text->data[org] == '\n')
		org++;

	if (org >= sz)
		return;

	if (ob->size)
		hoedown_buffer_putc(ob, '\n');

	hoedown_buffer_put(ob, text->data + org, sz - org);
	hoedown_buffer_putc(ob, '\n');
}

static int
rndr_triple_emphasis(hoedown_buffer *ob, const hoedown_buffer *content, const hoedown_renderer_data *data)
{
	if (!content || !content->size) return 0;
	HOEDOWN_BUFPUTSL(ob, "<strong><em>");
	hoedown_buffer_put(ob, content->data, content->size);
	HOEDOWN_BUFPUTSL(ob, "</em></strong>");
	return 1;
}

static void
rndr_hrule(hoedown_buffer *ob, const hoedown_renderer_data *data)
{
	hoedown_html_renderer_state *state = data->opaque;
	if (ob->size) hoedown_buffer_putc(ob, '\n');
	hoedown_buffer_puts(ob, USE_XHTML(state) ? "<hr/>\n" : "<hr>\n");
}

static int
put_image(hoedown_buffer *ob, const hoedown_buffer *link, const hoedown_buffer *title, const hoedown_buffer *alt, const hoedown_buffer *attr, int skip_id, const hoedown_renderer_data *data)
{
	hoedown_html_renderer_state *state = data->opaque;
	if (!link || !link->size) return 0;

	HOEDOWN_BUFPUTSL(ob, "<img src=\"");
	escape_href(ob, link->data, link->size);
	HOEDOWN_BUFPUTSL(ob, "\" alt=\"");

	if (alt && alt->size)
		escape_html(ob, alt->data, alt->size);

	if (title && title->size) {
		HOEDOWN_BUFPUTSL(ob, "\" title=\"");
		escape_html(ob, title->data, title->size); }

	hoedown_buffer_putc(ob, '"');
	if (attr && attr->size) {
		put_attributes(ob, attr->data, attr->size, NULL, skip_id, data);
	}

	hoedown_buffer_puts(ob, USE_XHTML(state) ? "/>" : ">");
	return 1;
}

static int
rndr_image(hoedown_buffer *ob, const hoedown_buffer *link, const hoedown_buffer *title, const hoedown_buffer *alt, const hoedown_buffer *attr, const hoedown_renderer_data *data)
{
	return put_image(ob, link, title, alt, attr, 0, data);
}

static int
rndr_raw_html(hoedown_buffer *ob, const hoedown_buffer *text, const hoedown_renderer_data *data)
{
	hoedown_html_renderer_state *state = data->opaque;

	/* ESCAPE overrides SKIP_HTML. It doesn't look to see if
	 * there are any valid tags, just escapes all of them. */
	if((state->flags & HOEDOWN_HTML_ESCAPE) != 0) {
		escape_html(ob, text->data, text->size);
		return 1;
	}

	if ((state->flags & HOEDOWN_HTML_SKIP_HTML) != 0)
		return 1;

	hoedown_buffer_put(ob, text->data, text->size);
	return 1;
}

static void
rndr_table(hoedown_buffer *ob, const hoedown_buffer *content, const hoedown_buffer *attr, const hoedown_renderer_data *data)
{
    if (ob->size) hoedown_buffer_putc(ob, '\n');
    HOEDOWN_BUFPUTSL(ob, "<table");
    if (attr) rndr_attributes(ob, attr->data, attr->size, NULL, data);
    HOEDOWN_BUFPUTSL(ob, ">\n");
    hoedown_buffer_put(ob, content->data, content->size);
    HOEDOWN_BUFPUTSL(ob, "</table>\n");
}

static void
rndr_table_header(hoedown_buffer *ob, const hoedown_buffer *content, const hoedown_renderer_data *data)
{
    if (ob->size) hoedown_buffer_putc(ob, '\n');
    HOEDOWN_BUFPUTSL(ob, "<thead>\n");
    hoedown_buffer_put(ob, content->data, content->size);
    HOEDOWN_BUFPUTSL(ob, "</thead>\n");
}

static void
rndr_table_body(hoedown_buffer *ob, const hoedown_buffer *content, const hoedown_renderer_data *data)
{
    if (ob->size) hoedown_buffer_putc(ob, '\n');
    HOEDOWN_BUFPUTSL(ob, "<tbody>\n");
    hoedown_buffer_put(ob, content->data, content->size);
    HOEDOWN_BUFPUTSL(ob, "</tbody>\n");
}

static void
rndr_tablerow(hoedown_buffer *ob, const hoedown_buffer *content, const hoedown_renderer_data *data)
{
	HOEDOWN_BUFPUTSL(ob, "<tr>\n");
	if (content) hoedown_buffer_put(ob, content->data, content->size);
	HOEDOWN_BUFPUTSL(ob, "</tr>\n");
}

static void
rndr_tablecell(hoedown_buffer *ob, const hoedown_buffer *content, hoedown_table_flags flags, const hoedown_renderer_data *data)
{
	if (flags & HOEDOWN_TABLE_HEADER) {
		HOEDOWN_BUFPUTSL(ob, "<th");
	} else {
		HOEDOWN_BUFPUTSL(ob, "<td");
	}

	switch (flags & HOEDOWN_TABLE_ALIGNMASK) {
	case HOEDOWN_TABLE_ALIGN_CENTER:
		HOEDOWN_BUFPUTSL(ob, " style=\"text-align: center\">");
		break;

	case HOEDOWN_TABLE_ALIGN_LEFT:
		HOEDOWN_BUFPUTSL(ob, " style=\"text-align: left\">");
		break;

	case HOEDOWN_TABLE_ALIGN_RIGHT:
		HOEDOWN_BUFPUTSL(ob, " style=\"text-align: right\">");
		break;

	default:
		HOEDOWN_BUFPUTSL(ob, ">");
	}

	if (content)
		hoedown_buffer_put(ob, content->data, content->size);

	if (flags & HOEDOWN_TABLE_HEADER) {
		HOEDOWN_BUFPUTSL(ob, "</th>\n");
	} else {
		HOEDOWN_BUFPUTSL(ob, "</td>\n");
	}
}

static int
rndr_superscript(hoedown_buffer *ob, const hoedown_buffer *content, const hoedown_renderer_data *data)
{
	if (!content || !content->size) return 0;
	HOEDOWN_BUFPUTSL(ob, "<sup>");
	hoedown_buffer_put(ob, content->data, content->size);
	HOEDOWN_BUFPUTSL(ob, "</sup>");
	return 1;
}

static void
rndr_normal_text(hoedown_buffer *ob, const hoedown_buffer *content, const hoedown_renderer_data *data)
{
	if (content)
		escape_html(ob, content->data, content->size);
}

static void
rndr_footnotes(hoedown_buffer *ob, const hoedown_buffer *content, const hoedown_renderer_data *data)
{
	hoedown_html_renderer_state *state = data->opaque;

	if (ob->size) hoedown_buffer_putc(ob, '\n');
	HOEDOWN_BUFPUTSL(ob, "<div class=\"footnotes\">\n");
	hoedown_buffer_puts(ob, USE_XHTML(state) ? "<hr/>\n" : "<hr>\n");
	HOEDOWN_BUFPUTSL(ob, "<ol>\n");

	if (content) hoedown_buffer_put(ob, content->data, content->size);

	HOEDOWN_BUFPUTSL(ob, "\n</ol>\n</div>\n");

	/* the renderer may be used for another document */
	state->last_footnote = 0;
}

static void
rndr_footnote_def(hoedown_buffer *ob, const hoedown_buffer *content, unsigned int num, const hoedown_renderer_data *data)
{
	size_t i = 0;
	int pfound = 0, in_script = 0;

	/* insert anchor at the end of first paragraph block */
	for (; content && i < content->size; i++) {
		const uint8_t *tag = content->data + i;
		size_t size = content->size - i;

		if (*tag != '<')
			continue;
		if (in_script) {
			in_script = hoedown_html_is_tag(tag, size, "script") != HOEDOWN_HTML_TAG_CLOSE;
		} else if (hoedown_html_is_tag(tag, size, "script") == HOEDOWN_HTML_TAG_OPEN) {
			in_script = 1;
		} else if (hoedown_html_is_tag(tag, size, "p") == HOEDOWN_HTML_TAG_CLOSE) {
			pfound = 1;
			break;
		}
	}

	hoedown_buffer_printf(ob, "\n<li id=\"fn%d\">\n", num);
	if (pfound) {
		hoedown_buffer_put(ob, content->data, i);
		hoedown_buffer_printf(ob, "&nbsp;<a href=\"#fnref%d\" rev=\"footnote\">&#8617;</a>", num);
		hoedown_buffer_put(ob, content->data + i, content->size - i);
	} else {
		if (content) hoedown_buffer_put(ob, content->data, content->size);
		hoedown_buffer_printf(ob, "<p><a href=\"#fnref%d\" rev=\"footnote\">&#8617;</a></p>\n", num);
	}
	HOEDOWN_BUFPUTSL(ob, "</li>\n");
}

static int
rndr_footnote_ref(hoedown_buffer *ob, unsigned int num, const hoedown_renderer_data *data)
{
	hoedown_html_renderer_state *state = data->opaque;

	/* footnotes are numbered in the order they are first referenced; only that
	 * first reference gets the id the footnote links back to */
	if (num > state->last_footnote) {
		state->last_footnote = num;
		hoedown_buffer_printf(ob, "<sup id=\"fnref%d\">", num);
	} else {
		HOEDOWN_BUFPUTSL(ob, "<sup>");
	}
	hoedown_buffer_printf(ob, "<a href=\"#fn%d\" rel=\"footnote\">%d</a></sup>", num, num);
	return 1;
}

static int
rndr_math(hoedown_buffer *ob, const hoedown_buffer *text, int displaymode, const hoedown_renderer_data *data)
{
	hoedown_buffer_put(ob, (const uint8_t *)(displaymode ? "\\[" : "\\("), 2);
	escape_html(ob, text->data, text->size);
	hoedown_buffer_put(ob, (const uint8_t *)(displaymode ? "\\]" : "\\)"), 2);
	return 1;
}

static void
toc_header(hoedown_buffer *ob, const hoedown_buffer *content, const hoedown_buffer *attr, int level, const hoedown_renderer_data *data)
{
	hoedown_html_renderer_state *state = data->opaque;

	hoedown_buffer explicit_id = { 0, 0, 0, 0, NULL, NULL, NULL };
	int listed = level <= state->toc_data.nesting_level;
	size_t i;

	/* use up the id even if the header isn't listed, so that repeated headers
	 * are numbered as they are in the document */
	if (attribute_id(attr, &explicit_id))
		use_header_id(explicit_id.data, explicit_id.size, data);

	if (listed || (state->flags & HOEDOWN_HTML_HEADER_ID)) {
		hoedown_buffer *id = hoedown_buffer_new(64);
		/* an empty id is counted as well, and needs a valid key */
		hoedown_buffer_grow(id, 1);
		if (!explicit_id.size && content && content->size)
			rndr_header_id(id, content->data, content->size, data);

		/* the output of nested blocks isn't part of the table of contents */
		if (!listed || (state->toc_output && ob != state->toc_output)) {
			hoedown_buffer_free(id);
			return;
		}

		if (level < state->toc_data.level_offset) {
			hoedown_buffer_free(id);
			state->toc_data.current_level++;
			return;
		}

		if (level > state->toc_data.current_level) {
			while (level > state->toc_data.current_level) {
				HOEDOWN_BUFPUTSL(ob, "<ul>\n<li>\n");
				state->toc_data.current_level++;
			}
		} else if (level < state->toc_data.current_level) {
			HOEDOWN_BUFPUTSL(ob, "</li>\n");
			while (level < state->toc_data.current_level) {
				HOEDOWN_BUFPUTSL(ob, "</ul>\n</li>\n");
				state->toc_data.current_level--;
			}
			HOEDOWN_BUFPUTSL(ob,"<li>\n");
		} else {
			HOEDOWN_BUFPUTSL(ob,"</li>\n<li>\n");
		}

		HOEDOWN_BUFPUTSL(ob, "<a href=\"#");
		escape_html(ob, explicit_id.data, explicit_id.size);
		for (i = 0; i < id->size; i++) {
			if (isascii(id->data[i]))
				hoedown_buffer_putc(ob, id->data[i]);
			else
				hoedown_buffer_printf(ob, "%%%02X", id->data[i]);
		}
		HOEDOWN_BUFPUTSL(ob, "\">");
		hoedown_buffer_free(id);

		if (content) {
			hoedown_buffer_put(ob, content->data, content->size);
		}
		HOEDOWN_BUFPUTSL(ob, "</a>\n");
	}
}

static int
toc_link(hoedown_buffer *ob, const hoedown_buffer *content, const hoedown_buffer *link, const hoedown_buffer *title, const hoedown_buffer *attr, const hoedown_renderer_data *data)
{
	if (content && content->size) hoedown_buffer_put(ob, content->data, content->size);
	return 1;
}

/* The body already carries the image id, so repeating it would duplicate it. */
static int
toc_image(hoedown_buffer *ob, const hoedown_buffer *link, const hoedown_buffer *title, const hoedown_buffer *alt, const hoedown_buffer *attr, const hoedown_renderer_data *data)
{
	return put_image(ob, link, title, alt, attr, 1, data);
}

static void
toc_initialize(hoedown_buffer *ob, int inline_render, const hoedown_renderer_data *data)
{
	hoedown_html_renderer_state *state = data->opaque;
	state->toc_output = ob;
	if (state->toc_data.header) {
		hoedown_buffer_printf(ob, "%s\n", state->toc_data.header);
	}
}

static void
toc_finalize(hoedown_buffer *ob, int inline_render, const hoedown_renderer_data *data)
{
	hoedown_html_renderer_state *state;

	if (inline_render)
		return;

	state = data->opaque;

	while (state->toc_data.current_level > 0) {
		HOEDOWN_BUFPUTSL(ob, "</li>\n</ul>\n");
		state->toc_data.current_level--;
		if (state->toc_data.current_level < state->toc_data.level_offset) {
			break;
		}
	}

	if (state->toc_data.footer) {
		hoedown_buffer_printf(ob, "%s\n", state->toc_data.footer);
	}

	state->toc_data.header_count = 0;
}

hoedown_renderer *
hoedown_html_toc_renderer_new(int nesting_level)
{
	static const hoedown_renderer cb_default = {
		NULL,

		NULL,
		NULL,
		toc_header,
		NULL,
		NULL,
		NULL,
		NULL,
		NULL,
		NULL,
		NULL,
		NULL,
		NULL,
		NULL,
		NULL,
		NULL,

		NULL,
		rndr_codespan,
		rndr_double_emphasis,
		rndr_emphasis,
		rndr_underline,
		rndr_highlight,
		rndr_quote,
		toc_image,
		NULL,
		toc_link,
		rndr_triple_emphasis,
		rndr_strikethrough,
		rndr_superscript,
		NULL,
		NULL,
		NULL,

		NULL,
		rndr_normal_text,

		toc_initialize,
		toc_finalize,

		NULL,

		NULL,
		NULL,
	};

	hoedown_html_renderer_state *state;
	hoedown_renderer *renderer;

	/* Prepare the state pointer */
	state = hoedown_malloc(sizeof(hoedown_html_renderer_state));
	memset(state, 0x0, sizeof(hoedown_html_renderer_state));

	state->toc_data.nesting_level = nesting_level;

	/* Prepare the renderer */
	renderer = hoedown_malloc(sizeof(hoedown_renderer));
	memcpy(renderer, &cb_default, sizeof(hoedown_renderer));

	state->hash.header_id = hoedown_hash_new(0);

	renderer->opaque = state;
	return renderer;
}

hoedown_renderer *
hoedown_html_renderer_new(hoedown_html_flags render_flags, int nesting_level)
{
	static const hoedown_renderer cb_default = {
		NULL,

		rndr_blockcode,
		rndr_blockquote,
		rndr_header,
		rndr_hrule,
		rndr_list,
		rndr_listitem,
		rndr_paragraph,
		rndr_table,
		rndr_table_header,
		rndr_table_body,
		rndr_tablerow,
		rndr_tablecell,
		rndr_footnotes,
		rndr_footnote_def,
		rndr_raw_block,

		rndr_autolink,
		rndr_codespan,
		rndr_double_emphasis,
		rndr_emphasis,
		rndr_underline,
		rndr_highlight,
		rndr_quote,
		rndr_image,
		rndr_linebreak,
		rndr_link,
		rndr_triple_emphasis,
		rndr_strikethrough,
		rndr_superscript,
		rndr_footnote_ref,
		rndr_math,
		rndr_raw_html,

		NULL,
		rndr_normal_text,

		NULL,
		NULL,

		NULL,

		NULL,
		NULL,
	};

	hoedown_html_renderer_state *state;
	hoedown_renderer *renderer;

	/* Prepare the state pointer */
	state = hoedown_malloc(sizeof(hoedown_html_renderer_state));
	memset(state, 0x0, sizeof(hoedown_html_renderer_state));

	state->flags = render_flags;
	state->toc_data.nesting_level = nesting_level;

	/* Prepare the renderer */
	renderer = hoedown_malloc(sizeof(hoedown_renderer));
	memcpy(renderer, &cb_default, sizeof(hoedown_renderer));

	if (render_flags & HOEDOWN_HTML_SKIP_HTML || render_flags & HOEDOWN_HTML_ESCAPE)
		renderer->blockhtml = NULL;

	state->hash.header_id = hoedown_hash_new(0);

	renderer->opaque = state;

	return renderer;
}

void
hoedown_html_renderer_free(hoedown_renderer *renderer)
{
	if (renderer->opaque) {
		hoedown_html_renderer_state *state = renderer->opaque;
		if (state->hash.header_id) {
			hoedown_hash_free(state->hash.header_id);
		}
	}
	free(renderer->opaque);
	free(renderer);
}
