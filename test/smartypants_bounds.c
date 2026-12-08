/*
 * Regression test for out-of-bounds reads in hoedown_html_smartypants().
 *
 * Every SmartyPants callback is handed the number of bytes left in the input
 * window, and several of them looked one byte past that window when the
 * pattern they recognise sat at the very end of the input.  The input is
 * copied into an exactly sized heap allocation below, with no trailing NUL,
 * so AddressSanitizer reports the over-read instead of quietly picking up an
 * adjacent heap byte; before the fix every case here tripped a
 * heap-buffer-overflow READ.
 */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>

#include "buffer.h"
#include "html.h"

static void
smartypants(const char *input)
{
	size_t size = strlen(input);
	uint8_t *in = malloc(size);
	hoedown_buffer *ob = hoedown_buffer_new(64);

	memcpy(in, input, size);
	hoedown_html_smartypants(ob, in, size);

	hoedown_buffer_free(ob);
	free(in);
}

int
main(void)
{
	/* smartypants_cb__ltag: '<' with no '>' left in the input. */
	smartypants("5 < 6");

	/* smartypants_cb__ltag: a comment that is never closed. */
	smartypants("<!--x");

	/* smartypants_cb__ltag: a skipped tag that is never closed. */
	smartypants("<pre>x");

	/* smartypants_cb__dquote: a double quote as the last byte. */
	smartypants("say \"");

	/* smartypants_squote: a single quote as the last byte. */
	smartypants("it'");

	/* smartypants_squote: 's, 't, 'm or 'd at the end of the input. */
	smartypants("it's");

	/* smartypants_squote: 're, 'll or 've at the end of the input. */
	smartypants("you've");

	/* smartypants_cb__amp: the same, reached through an &#39; entity. */
	smartypants("it&#39;s");

	printf("ok\n");
	return 0;
}
