#include "boot_format.h"
#ifndef AW_FORMAT_STANDALONE
#include "cpu.h"
#endif
#include <errno.h>
#include <float.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct Output {
  void *destination;
  size_t capacity, length;
  int wide;
};
static unsigned unit(const void *text, size_t position, int wide) {
  if (!wide)
    return ((const unsigned char *)text)[position];
  uint16_t value;
  memcpy(&value, (const unsigned char *)text + position * 2, 2);
  return value;
}
static void store(struct Output *out, size_t position, unsigned value) {
  if (!out->destination || position >= out->capacity)
    return;
  if (out->wide) {
    uint16_t v = (uint16_t)value;
    memcpy((unsigned char *)out->destination + position * 2, &v, 2);
  } else
    ((unsigned char *)out->destination)[position] = (unsigned char)value;
}
static int append(struct Output *out, const void *text, size_t length) {
  if (length > INT_MAX || out->length > INT_MAX - length) {
    errno = EOVERFLOW;
    return -1;
  }
  size_t available =
      out->length < out->capacity ? out->capacity - out->length : 0;
  size_t copied = length < available ? length : available;
  if (out->destination && copied)
    memcpy((unsigned char *)out->destination +
               out->length * (out->wide ? 2 : 1),
           text, copied * (out->wide ? 2 : 1));
  out->length += length;
  return 0;
}
static int padding(struct Output *out, size_t length) {
  if (length > INT_MAX || out->length > INT_MAX - length) {
    errno = EOVERFLOW;
    return -1;
  }
  size_t available =
      out->length < out->capacity ? out->capacity - out->length : 0;
  size_t copied = length < available ? length : available;
  for (size_t i = 0; i < copied; ++i)
    store(out, out->length + i, ' ');
  out->length += length;
  return 0;
}
static uint64_t argument(const uint64_t **slots) {
  uint64_t value;
  memcpy(&value, *slots, sizeof(value));
  *slots = (const uint64_t *)((const unsigned char *)*slots + sizeof(value));
  return value;
}
/* Conversion is explicit: Linux wchar_t is not Windows' two-byte wchar_t. */
static int string(struct Output *out, const void *text, int input_wide,
                  int width, int precision, int left, int character) {
  static const char missing[] = "(null)";
  static const uint16_t wmissing[] = {'(', 'n', 'u', 'l', 'l', ')', 0};
  if (!text)
    text = input_wide ? (const void *)wmissing : (const void *)missing;
  void *converted = NULL;
  size_t count = 0;
  if (input_wide == out->wide) {
    if (character)
      count = 1;
    else
      while ((precision < 0 || count < (size_t)precision) &&
             unit(text, count, input_wide))
        ++count;
  } else {
    size_t allocated = 32;
    converted = malloc(allocated * (out->wide ? 2 : 1));
    if (!converted)
      return -1;
    size_t i = 0;
    while ((!character || i == 0) &&
           (precision < 0 || count < (size_t)precision) &&
           (character || unit(text, i, input_wide))) {
      unsigned code = unit(text, i++, input_wide), encoded[4];
      size_t n = 0;
      if (input_wide) {
        if (code >= 0xd800 && code <= 0xdbff) {
          unsigned low = !character ? unit(text, i++, 1) : 0;
          if (low < 0xdc00 || low > 0xdfff)
            goto invalid_encoding;
          code = 0x10000 + ((code - 0xd800) << 10) + (low - 0xdc00);
        } else if (code >= 0xdc00 && code <= 0xdfff)
          goto invalid_encoding;
        if (code < 0x80)
          encoded[n++] = code;
        else if (code < 0x800) {
          encoded[n++] = 0xc0 | (code >> 6);
          encoded[n++] = 0x80 | (code & 63);
        } else if (code < 0x10000) {
          encoded[n++] = 0xe0 | (code >> 12);
          encoded[n++] = 0x80 | ((code >> 6) & 63);
          encoded[n++] = 0x80 | (code & 63);
        } else {
          encoded[n++] = 0xf0 | (code >> 18);
          encoded[n++] = 0x80 | ((code >> 12) & 63);
          encoded[n++] = 0x80 | ((code >> 6) & 63);
          encoded[n++] = 0x80 | (code & 63);
        }
      } else {
        unsigned needed = code < 0x80                    ? 0
                          : code >= 0xc2 && code <= 0xdf ? 1
                          : code >= 0xe0 && code <= 0xef ? 2
                          : code >= 0xf0 && code <= 0xf4 ? 3
                                                         : 4;
        if (needed == 4 || (character && needed))
          goto invalid_encoding;
        unsigned minimum = needed == 1   ? 0x80
                           : needed == 2 ? 0x800
                           : needed == 3 ? 0x10000
                                         : 0;
        if (needed)
          code &= (1u << (6 - needed)) - 1;
        for (unsigned j = 0; j < needed; ++j) {
          unsigned c = unit(text, i++, 0);
          if ((c & 0xc0) != 0x80)
            goto invalid_encoding;
          code = (code << 6) | (c & 63);
        }
        if (code < minimum || code > 0x10ffff ||
            (code >= 0xd800 && code <= 0xdfff))
          goto invalid_encoding;
        if (code < 0x10000)
          encoded[n++] = code;
        else {
          code -= 0x10000;
          encoded[n++] = 0xd800 + (code >> 10);
          encoded[n++] = 0xdc00 + (code & 1023);
        }
      }
      if (precision >= 0 && count + n > (size_t)precision)
        break;
      if (count > INT_MAX - n) {
        free(converted);
        errno = EOVERFLOW;
        return -1;
      }
      if (count + n > allocated) {
        size_t next = allocated * 2;
        if (next < count + n)
          next = count + n;
        void *grown = realloc(converted, next * (out->wide ? 2 : 1));
        if (!grown) {
          free(converted);
          return -1;
        }
        converted = grown;
        allocated = next;
      }
      for (size_t j = 0; j < n; ++j) {
        if (out->wide)
          ((uint16_t *)converted)[count++] = (uint16_t)encoded[j];
        else
          ((unsigned char *)converted)[count++] = (unsigned char)encoded[j];
      }
    }
    text = converted;
  }
  size_t pad = width > 0 && (size_t)width > count ? (size_t)width - count : 0;
  int status = (!left && padding(out, pad)) || append(out, text, count) ||
               (left && padding(out, pad));
  free(converted);
  return status ? -1 : 0;
invalid_encoding:
  free(converted);
  errno = EILSEQ;
  return -1;
}
static int decimal(const void *format, size_t *position, int wide) {
  unsigned result = 0, c;
  while ((c = unit(format, *position, wide)) >= '0' && c <= '9') {
    if (result > ((unsigned)INT_MAX - (c - '0')) / 10) {
      errno = EOVERFLOW;
      return -1;
    }
    result = result * 10 + c - '0';
    ++*position;
  }
  return (int)result;
}
/* A decimal half tie has one remaining factor of two in the denominator.
   This identifies exact binary half ties without multiplying by a large 10^n.
 */
static double legacy_round(double value, unsigned conversion, int precision) {
  if (!isfinite(value) || value == 0 || conversion == 'a' || conversion == 'A')
    return value;
  int64_t digits = precision < 0 ? 6 : precision;
  if (conversion == 'g' || conversion == 'G') {
    if (!digits)
      digits = 1;
    digits -= 1 + (int)floor(log10(fabs(value)));
  } else if (conversion == 'e' || conversion == 'E')
    digits -= (int)floor(log10(fabs(value)));
  uint64_t bits;
  memcpy(&bits, &value, 8);
  unsigned exponent = (unsigned)((bits >> 52) & 2047);
  uint64_t mantissa = bits & UINT64_C(0xfffffffffffff);
  if (exponent)
    mantissa |= UINT64_C(1) << 52;
  int power = (exponent ? (int)exponent - 1075 : -1074);
  if (digits < 0)
    for (int64_t n = digits; n < 0; ++n) {
      if (mantissa % 5)
        return value;
      mantissa /= 5;
    }
  if (mantissa && power + digits + __builtin_ctzll(mantissa) == -1)
    return nextafter(value, signbit(value) ? -INFINITY : INFINITY);
  return value;
}
static int engine(uint64_t options, void *destination, size_t capacity,
                  const void *format, const uint64_t *arguments, int wide) {
  struct Output out = {destination, capacity, 0, wide};
  if (!format || (!destination && capacity)) {
    errno = EINVAL;
    return -1;
  }
  for (size_t i = 0; unit(format, i, wide);) {
    unsigned c = unit(format, i++, wide);
    if (c != '%') {
      uint16_t w = (uint16_t)c;
      unsigned char b = (unsigned char)c;
      if (append(&out, wide ? (void *)&w : (void *)&b, 1))
        goto error;
      continue;
    }
    if (unit(format, i, wide) == '%') {
      ++i;
      uint16_t w = '%';
      char b = '%';
      if (append(&out, wide ? (void *)&w : (void *)&b, 1))
        goto error;
      continue;
    }
    char flags[8] = {0};
    size_t flag_count = 0;
    int left = 0;
    while ((c = unit(format, i, wide)) && c <= 127 && strchr("-+ #0", (int)c)) {
      if (!strchr(flags, (int)c)) {
        if (flag_count >= sizeof(flags) - 1) {
          errno = EINVAL;
          goto error;
        }
        flags[flag_count++] = (char)c;
      }
      if (c == '-')
        left = 1;
      ++i;
    }
    int width;
    if (unit(format, i, wide) == '*') {
      ++i;
      if (!arguments) {
        errno = EINVAL;
        goto error;
      }
      width = (int32_t)argument(&arguments);
      if (width == INT_MIN) {
        errno = EOVERFLOW;
        goto error;
      }
      if (width < 0) {
        width = -width;
        left = 1;
        if (!strchr(flags, '-'))
          flags[flag_count++] = '-';
      }
    } else if ((width = decimal(format, &i, wide)) < 0)
      goto error;
    int precision = -1;
    if (unit(format, i, wide) == '.') {
      ++i;
      if (unit(format, i, wide) == '*') {
        ++i;
        if (!arguments) {
          errno = EINVAL;
          goto error;
        }
        precision = (int32_t)argument(&arguments);
        if (precision < 0)
          precision = -1;
      } else if ((precision = decimal(format, &i, wide)) < 0)
        goto error;
    }
    enum { NONE, HH, H, L, LL, Z, T, J, W, LDOUBLE } modifier = NONE;
    c = unit(format, i, wide);
    if (c == 'h') {
      ++i;
      modifier = H;
      if (unit(format, i, wide) == 'h') {
        ++i;
        modifier = HH;
      }
    } else if (c == 'l') {
      ++i;
      modifier = L;
      if (unit(format, i, wide) == 'l') {
        ++i;
        modifier = LL;
      }
    } else if (c == 'I') {
      ++i;
      modifier = Z;
      if (unit(format, i, wide) == '3' && unit(format, i + 1, wide) == '2') {
        i += 2;
        modifier = NONE;
      } else if (unit(format, i, wide) == '6' &&
                 unit(format, i + 1, wide) == '4') {
        i += 2;
        modifier = LL;
      }
    } else if (c == 'z') {
      ++i;
      modifier = Z;
    } else if (c == 't') {
      ++i;
      modifier = T;
    } else if (c == 'j') {
      ++i;
      modifier = J;
    } else if (c == 'w') {
      ++i;
      modifier = W;
    } else if (c == 'L') {
      ++i;
      modifier = LDOUBLE;
    }
    c = unit(format, i++, wide);
    if (!c || c > 127 || c == 'n' || !arguments) {
      errno = EINVAL;
      goto error;
    }
    uint64_t value = argument(&arguments);
    if (c == 's' || c == 'S' || c == 'c' || c == 'C') {
      int default_wide = wide && (options & 4);
      int input_wide = modifier == L || modifier == W    ? 1
                       : modifier == H || modifier == HH ? 0
                       : (c == 'S' || c == 'C')          ? !default_wide
                                                         : default_wide;
      if (modifier != NONE && modifier != L && modifier != W && modifier != H &&
          modifier != HH) {
        errno = EINVAL;
        goto error;
      }
      if (c == 'c' || c == 'C') {
        uint16_t w = (uint16_t)value;
        unsigned char b = (unsigned char)value;
        if (string(&out, input_wide ? (void *)&w : (void *)&b, input_wide,
                   width, -1, left, 1))
          goto error;
      } else if (string(&out, (const void *)(uintptr_t)value, input_wide, width,
                        precision, left, 0))
        goto error;
      continue;
    }
    char specifier[96];
    int prefix = snprintf(specifier, sizeof(specifier), "%%%s", flags);
    if (width)
      prefix +=
          snprintf(specifier + prefix, sizeof(specifier) - prefix, "%d", width);
    if (c == 'p') {
      c = 'X';
      modifier = LL;
      precision = 16;
    }
    if (precision >= 0)
      prefix += snprintf(specifier + prefix, sizeof(specifier) - prefix, ".%d",
                         precision);
    int result;
    char *number = NULL;
    if (strchr("diuoxX", (int)c)) {
      if (modifier == W || modifier == LDOUBLE) {
        errno = EINVAL;
        goto error;
      }
      snprintf(specifier + prefix, sizeof(specifier) - prefix, "ll%c", (char)c);
      int is_signed = c == 'd' || c == 'i';
      int64_t signed_value =
          modifier == LL || modifier == Z || modifier == T || modifier == J
              ? (int64_t)value
              : (int32_t)value;
      uint64_t unsigned_value =
          modifier == LL || modifier == Z || modifier == T || modifier == J
              ? value
              : (uint32_t)value;
      if (modifier == HH) {
        signed_value = (int8_t)value;
        unsigned_value = (uint8_t)value;
      } else if (modifier == H) {
        signed_value = (int16_t)value;
        unsigned_value = (uint16_t)value;
      }
      result = is_signed ? snprintf(NULL, 0, specifier, (long long)signed_value)
                         : snprintf(NULL, 0, specifier,
                                    (unsigned long long)unsigned_value);
      if (result < 0)
        goto error;
      number = malloc((size_t)result + 1);
      if (!number)
        goto error;
      if (is_signed)
        snprintf(number, (size_t)result + 1, specifier,
                 (long long)signed_value);
      else
        snprintf(number, (size_t)result + 1, specifier,
                 (unsigned long long)unsigned_value);
    } else if (strchr("fFeEgGaA", (int)c)) {
      if (modifier != NONE && modifier != L && modifier != LDOUBLE) {
        errno = EINVAL;
        goto error;
      }
      specifier[prefix++] = (char)c;
      specifier[prefix] = 0;
      double v;
      memcpy(&v, &value, 8);
      if (!(options & 32))
        v = legacy_round(v, c, precision);
      result = snprintf(NULL, 0, specifier, v);
      if (result < 0)
        goto error;
      number = malloc((size_t)result + 2);
      if (!number)
        goto error;
      snprintf(number, (size_t)result + 1, specifier, v);
      if (options & 16) {
        char *e = strrchr(number, 'e');
        if (!e)
          e = strrchr(number, 'E');
        if (e && (e[1] == '+' || e[1] == '-') &&
            strspn(e + 2, "0123456789") == 2) {
          memmove(e + 3, e + 2, strlen(e + 2) + 1);
          e[2] = '0';
          int old_result = result++;
          if (old_result == width) {
            size_t remove = SIZE_MAX;
            if (left && number[result - 1] == ' ')
              remove = (size_t)result - 1;
            else if (!left) {
              size_t spaces = strspn(number, " ");
              size_t sign_space =
                  v >= 0 && strchr(flags, ' ') && !strchr(flags, '+') ? 1 : 0;
              if (spaces > sign_space)
                remove = 0;
              else if (strchr(flags, '0')) {
                size_t sign =
                    number[0] == '+' || number[0] == '-' || number[0] == ' ';
                if (number[sign] == '0' && number[sign + 1] >= '0' &&
                    number[sign + 1] <= '9')
                  remove = sign;
              }
            }
            if (remove != SIZE_MAX) {
              memmove(number + remove, number + remove + 1,
                      (size_t)result - remove);
              --result;
            }
          }
        }
      }
    } else {
      errno = EINVAL;
      goto error;
    }
    if (wide) {
      uint16_t *units = malloc(((size_t)result + 1) * 2);
      if (!units) {
        free(number);
        goto error;
      }
      for (int n = 0; n < result; ++n)
        units[n] = (unsigned char)number[n];
      int status = append(&out, units, (size_t)result);
      free(units);
      free(number);
      if (status)
        goto error;
    } else {
      int status = append(&out, number, (size_t)result);
      free(number);
      if (status)
        goto error;
    }
  }
  if (!destination)
    return (int)out.length;
  if (!capacity && !(options & 3)) {
    errno = EINVAL;
    return -1;
  }
  if (options & 1) {
    if (out.length < capacity)
      store(&out, out.length, 0);
    return out.length <= capacity ? (int)out.length : -1;
  }
  if (capacity)
    store(&out, out.length < capacity ? out.length : capacity - 1, 0);
  if (options & 2)
    return (int)out.length;
  return out.length < capacity ? (int)out.length : -2;
error:
  if (destination && capacity)
    store(&out,
          options & 2             ? 0
          : out.length < capacity ? out.length
                                  : capacity - 1,
          0);
  return -1;
}
int aw_win64_format(uint64_t options, char *destination, size_t capacity,
                    const char *format, const uint64_t *arguments) {
  return engine(options, destination, capacity, format, arguments, 0);
}
int aw_win64_wformat(uint64_t options, uint16_t *destination, size_t capacity,
                     const uint16_t *format, const uint64_t *arguments) {
  return engine(options, destination, capacity, format, arguments, 1);
}
#ifndef AW_FORMAT_STANDALONE
void F_140117610(CPU *c) {
  int result = aw_win64_wformat(c->rcx, (uint16_t *)(uintptr_t)c->rdx, c->r8,
                                (const uint16_t *)(uintptr_t)c->r9,
                                (const uint64_t *)(uintptr_t)rd64(c->rsp + 48));
  c->rax = (uint32_t)result;
  c->rsp += 8;
}
void F_14011786c(CPU *c) {
  int result = aw_win64_format(c->rcx, (char *)(uintptr_t)c->rdx, c->r8,
                               (const char *)(uintptr_t)c->r9,
                               (const uint64_t *)(uintptr_t)rd64(c->rsp + 48));
  c->rax = (uint32_t)result;
  c->rsp += 8;
}
#endif
