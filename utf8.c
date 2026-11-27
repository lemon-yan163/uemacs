#include "utf8.h"

#include <wchar.h>

/*
 * How many terminal columns a character takes.  wcwidth() needs the
 * locale to have been set, which main.c does.  If the locale is not a
 * UTF-8 one wcwidth() gives up on every non-ASCII character, so fall
 * back to the East Asian widths by hand: the characters this editor is
 * likely to see are either one column, two columns, or combining.
 */
static int wide_char(unicode_t c)
{
	return (c >= 0x1100 && c <= 0x115f) ||	/* Hangul Jamo */
	       (c >= 0x2e80 && c <= 0x303e) ||	/* CJK radicals, punctuation */
	       (c >= 0x3041 && c <= 0x33ff) ||	/* Kana, CJK compatibility */
	       (c >= 0x3400 && c <= 0x4dbf) ||	/* CJK extension A */
	       (c >= 0x4e00 && c <= 0x9fff) ||	/* CJK unified ideographs */
	       (c >= 0xa000 && c <= 0xa4cf) ||	/* Yi */
	       (c >= 0xac00 && c <= 0xd7a3) ||	/* Hangul syllables */
	       (c >= 0xf900 && c <= 0xfaff) ||	/* CJK compatibility ideographs */
	       (c >= 0xfe10 && c <= 0xfe19) ||	/* vertical forms */
	       (c >= 0xfe30 && c <= 0xfe6f) ||	/* CJK compatibility forms */
	       (c >= 0xff00 && c <= 0xff60) ||	/* fullwidth forms */
	       (c >= 0xffe0 && c <= 0xffe6) ||
	       (c >= 0x1f300 && c <= 0x1f64f) ||	/* emoji */
	       (c >= 0x1f900 && c <= 0x1f9ff) ||
	       (c >= 0x20000 && c <= 0x3fffd);	/* CJK extensions B and up */
}

static int combining_char(unicode_t c)
{
	return (c >= 0x0300 && c <= 0x036f) ||
	       (c >= 0x1ab0 && c <= 0x1aff) ||
	       (c >= 0x1dc0 && c <= 0x1dff) ||
	       (c >= 0x20d0 && c <= 0x20ff) ||
	       (c >= 0xfe20 && c <= 0xfe2f);
}

int utf8_width(unicode_t c)
{
	int width = wcwidth((wchar_t)c);

	if (width >= 0)
		return width;
	if (wide_char(c))
		return 2;
	if (combining_char(c))
		return 0;
	return 1;
}

/*
 * utf8_to_unicode()
 *
 * Convert a UTF-8 sequence to its unicode value, and return the length of
 * the sequence in bytes.
 *
 * NOTE! Invalid UTF-8 will be converted to a one-byte sequence, so you can
 * either use it as-is (ie as Latin1) or you can check for invalid UTF-8
 * by checking for a length of 1 and a result > 127.
 *
 * NOTE 2! This does *not* verify things like minimality. So overlong forms
 * are happily accepted and decoded, as are the various "invalid values".
 */
unsigned utf8_to_unicode(char *line, unsigned index, unsigned len, unicode_t *res)
{
	unsigned value;
	unsigned char c = line[index];
	unsigned bytes, mask, i;

	*res = c;
	line += index;
	len -= index;

	/*
	 * 0xxxxxxx is valid utf8
	 * 10xxxxxx is invalid UTF-8, we assume it is Latin1
	 */
	if (c < 0xc0)
		return 1;

	/* Ok, it's 11xxxxxx, do a stupid decode */
	mask = 0x20;
	bytes = 2;
	while (c & mask) {
		bytes++;
		mask >>= 1;
	}

	/* Invalid? Do it as a single byte Latin1 */
	if (bytes > 4)
		return 1;
	if (bytes > len)
		return 1;

	value = c & (mask - 1);

	/* Ok, do the bytes */
	for (i = 1; i < bytes; i++) {
		c = line[i];
		if ((c & 0xc0) != 0x80)
			return 1;
		value = (value << 6) | (c & 0x3f);
	}
	if (value > 0x10FFFF || (value >= 0xD800 && value <= 0xDFFF))
		return 1;
	*res = value;
	return bytes;
}

static void reverse_string(char *begin, char *end)
{
	do {
		char a = *begin, b = *end;
		*end = a;
		*begin = b;
		begin++;
		end--;
	} while (begin < end);
}

/*
 * unicode_to_utf8()
 *
 * Convert a unicode value to its canonical utf-8 sequence.
 *
 * NOTE! This does not check for - or care about - the "invalid" unicode
 * values.  Also, converting a utf-8 sequence to unicode and back does
 * *not* guarantee the same sequence, since this generates the shortest
 * possible sequence, while utf8_to_unicode() accepts both Latin1 and
 * overlong utf-8 sequences.
 */
unsigned unicode_to_utf8(unsigned int c, char *utf8)
{
	int bytes = 1;

	if (c > 0x10FFFF || (c >= 0xD800 && c <= 0xDFFF))
		c = 0xFFFD;

	*utf8 = c;
	if (c > 0x7f) {
		int prefix = 0x40;
		char *p = utf8;
		do {
			*p++ = 0x80 + (c & 0x3f);
			bytes++;
			prefix >>= 1;
			c >>= 6;
		} while (c >= prefix);
		*p = c - 2 * prefix;
		reverse_string(utf8, p);
	}
	return bytes;
}
