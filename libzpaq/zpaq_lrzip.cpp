/*
 * lrzip glue for libzpaq 7.15 — memory-buffer Reader/Writer, C API, error handler.
 * Preserves write-bounds checks (malicious/corrupt archives) and progress display.
 *
 * Copyright (C) 2011-2026 Con Kolivas
 * libzpaq 7.15 is public domain (Matt Mahoney).
 */

#include "libzpaq.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdexcept>
#include <string>

#ifndef uchar
#define uchar unsigned char
#endif

typedef int64_t i64;

#define likely(x)	__builtin_expect(!!(x), 1)
#define unlikely(x)	__builtin_expect(!!(x), 0)

/* Application-provided error sink required by libzpaq 7.x. Throw rather
 * than exit so failures unwind to the extern "C" entry points below and
 * are returned to lrzip as errors. */
namespace libzpaq {
void error(const char* msg)
{
	throw std::runtime_error(msg ? msg : "unknown error");
}
}

/* Thrown by bufWrite to stop libzpaq as soon as output exceeds its bound */
struct bufOverflow {};

/*
 * Clamp to classic Compressor::startBlock levels 1..3 (min/mid/max.cfg).
 *
 * libzpaq 7.x method strings "1".."5" are a *different* family (fast LZ77 /
 * mixed methods for the zpaq archiver). Using those made -z much faster and
 * weaker than pre-7.15 lrzip (and often weaker than LZMA). Docs map classic
 * levels ~ to methods "3"/"4"/"5", but startBlock(level) is the real old path.
 *
 * lrzip still passes compression_level/4+1 (1..3) from stream.c.
 */
static int zpaq_classic_level(int level)
{
	if (level < 1)
		return 1;
	if (level > 3)
		return 3;
	return level;
}

struct bufRead: public libzpaq::Reader {
	uchar *s_buf;
	i64 *s_len;
	i64 total_len;
	int *last_pct;
	bool progress;
	long thread;
	FILE *msgout;

	bufRead(uchar *buf_, i64 *n_, i64 total_len_, int *last_pct_,
		bool progress_, long thread_, FILE *msgout_)
		: s_buf(buf_), s_len(n_), total_len(total_len_),
		  last_pct(last_pct_), progress(progress_),
		  thread(thread_), msgout(msgout_) {}

	int get() {
		/* CVE-2017-8842: never divide by zero when total_len == 0 */
		if (progress && total_len > 0 && !(*s_len % 128)) {
			int pct = (int)((total_len - *s_len) * 100 / total_len);

			if (pct / 10 != *last_pct / 10) {
				int i;

				fprintf(msgout, "\r\t\t\tZPAQ\t");
				for (i = 0; i < thread; i++)
					fprintf(msgout, "\t");
				fprintf(msgout, "%ld:%i%%  \r",
					thread + 1, pct);
				fflush(msgout);
				*last_pct = pct;
			}
		}

		if (likely(*s_len > 0)) {
			(*s_len)--;
			return (int)(uchar)*s_buf++;
		}
		return -1;
	}

	int read(char *buf, int n) {
		if (unlikely(n < 0))
			return 0;
		if (unlikely((i64)n > *s_len))
			n = (int)*s_len;

		if (likely(n > 0)) {
			*s_len -= n;
			memcpy(buf, s_buf, (size_t)n);
			s_buf += n;
		}
		return n;
	}
};

struct bufWrite: public libzpaq::Writer {
	uchar *c_buf;
	i64 *c_len;
	i64 max_len;

	bufWrite(uchar *buf_, i64 *n_, i64 max_ = -1LL)
		: c_buf(buf_), c_len(n_), max_len(max_) {}

	void put(int c) {
		if (*c_len < 0)
			throw bufOverflow();
		if (max_len >= 0 && *c_len >= max_len) {
			*c_len = -1;
			throw bufOverflow();
		}
		c_buf[(*c_len)++] = static_cast<uchar>(c);
	}

	void write(const char *buf, int n) {
		if (n <= 0)
			return;
		if (*c_len < 0)
			throw bufOverflow();
		if (max_len < 0) {
			memcpy(c_buf + *c_len, buf, (size_t)n);
			*c_len += n;
			return;
		}
		{
			i64 avail = max_len - *c_len;

			if (avail <= 0 || (i64)n > avail) {
				*c_len = -1;
				throw bufOverflow();
			}
		}
		memcpy(c_buf + *c_len, buf, (size_t)n);
		*c_len += n;
	}
};

/* Collects libzpaq output, used to capture block headers */
struct strWrite: public libzpaq::Writer {
	std::string s;

	void put(int c) {
		s += static_cast<char>(c);
	}
};

/*
 * lrzip only ever writes the three classic models (min/mid/max.cfg, the
 * same in 0.6x). Decompression accepts nothing else, so libzpaq's JIT
 * never compiles ZPAQL bytecode supplied by an archive, and component
 * sizes and run time stay those of the known models. The reference
 * headers come from Compressor::startBlock() itself: after "zPQ", level
 * and type it writes the header exactly as Decompresser::hcomp() does.
 */
static const std::string *zpaq_model_headers()
{
	std::string *m = new std::string[3];
	int level;

	for (level = 1; level <= 3; level++) {
		libzpaq::Compressor c;
		strWrite out;

		c.setOutput(&out);
		c.startBlock(level);
		m[level - 1] = out.s.substr(5);
	}
	return m;
}

static bool zpaq_known_model(const std::string &hdr)
{
	/* Built once, thread safe as a function-local static */
	static const std::string *models = zpaq_model_headers();
	int i;

	for (i = 0; i < 3; i++) {
		if (hdr == models[i])
			return true;
	}
	return false;
}

/* Returns -1 if the output would exceed c_size bytes or on libzpaq error. */
extern "C" int zpaq_compress(uchar *c_buf, i64 *c_len, i64 c_size, uchar *s_buf, i64 s_len,
			     int level, FILE *msgout, bool progress, long thread)
{
	i64 total_len = s_len;
	int last_pct = 100;
	int classic = zpaq_classic_level(level);

	bufRead bufR(s_buf, &s_len, total_len, &last_pct, progress, thread, msgout);
	bufWrite bufW(c_buf, c_len, c_size);

	/* Classic min/mid/max models (same family as pre-7.15 lrzip -z).
	 * Do not use libzpaq::compress(..., "1".."5") — those are the
	 * archiver's fast methods, not the old context-mixing levels. */
	try {
		libzpaq::Compressor c;

		c.setInput(&bufR);
		c.setOutput(&bufW);
		c.startBlock(classic);
		c.startSegment();
		c.postProcess();
		c.compress();
		c.endSegment(); /* no SHA-1; lrzip has its own integrity */
		c.endBlock();
	} catch (const bufOverflow &) {
		return -1;
	} catch (const std::exception &e) {
		fprintf(stderr, "libzpaq error: %s\n", e.what());
		return -1;
	}
	return (*c_len < 0) ? -1 : 0;
}

extern "C" int zpaq_decompress(uchar *s_buf, i64 *d_len, uchar *c_buf, i64 c_len,
			       FILE *msgout, bool progress, long thread,
			       i64 expected_len)
{
	i64 total_len = c_len;
	int last_pct = 100;

	bufRead bufR(c_buf, &c_len, total_len, &last_pct, progress, thread, msgout);
	bufWrite bufW(s_buf, d_len, expected_len);

	try {
		libzpaq::Decompresser d;

		d.setInput(&bufR);
		d.setOutput(&bufW);
		while (d.findBlock()) {
			strWrite hdr;

			d.hcomp(&hdr);
			if (unlikely(!zpaq_known_model(hdr.s))) {
				fprintf(stderr, "libzpaq error: unrecognised zpaq model in archive\n");
				return -1;
			}
			while (d.findFilename()) {
				strWrite pcomp;

				d.readComment();
				/* Load any postprocessor without running it;
				 * lrzip never writes one. */
				d.decompress(0);
				if (unlikely(d.pcomp(&pcomp))) {
					fprintf(stderr, "libzpaq error: unexpected zpaq postprocessor in archive\n");
					return -1;
				}
				d.decompress();
				d.readSegmentEnd();
			}
		}
	} catch (const bufOverflow &) {
		return -1; /* write past expected_len / corrupt input */
	} catch (const std::exception &e) {
		fprintf(stderr, "libzpaq error: %s\n", e.what());
		return -1;
	}
	if (*d_len < 0)
		return -1;
	return 0;
}
