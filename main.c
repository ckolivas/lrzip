/*
   Copyright (C) 2006-2016,2021-2022,2026 Con Kolivas
   Copyright (C) 2011 Peter Hyman
   Copyright (C) 1998-2003 Andrew Tridgell

   This program is free software; you can redistribute it and/or modify
   it under the terms of the GNU General Public License as published by
   the Free Software Foundation; either version 2 of the License, or
   (at your option) any later version.

   This program is distributed in the hope that it will be useful,
   but WITHOUT ANY WARRANTY; without even the implied warranty of
   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
   GNU General Public License for more details.

   You should have received a copy of the GNU General Public License
   along with this program. If not, see <http://www.gnu.org/licenses/>.
*/
/* lrzip compression - main program */

#ifdef HAVE_CONFIG_H
# include "config.h"
#endif

#include <signal.h>
#ifdef HAVE_UNISTD_H
# include <unistd.h>
#endif
#ifdef HAVE_SYS_TIME_H
# include <sys/time.h>
#endif
#ifdef HAVE_SYS_RESOURCE_H
# include <sys/resource.h>
#endif
#ifdef HAVE_SYS_TYPES_H
# include <sys/types.h>
#endif
#ifdef HAVE_SYS_STAT_H
# include <sys/stat.h>
#endif

#include <termios.h>
#include <sys/mman.h>
#ifdef HAVE_ENDIAN_H
# include <endian.h>
#elif HAVE_SYS_ENDIAN_H
# include <sys/endian.h>
#endif
#ifdef HAVE_ARPA_INET_H
# include <arpa/inet.h>
#endif

#include <dirent.h>
#include <getopt.h>
#include <libgen.h>
#include <inttypes.h>

#include "rzip.h"
#include "lrzip_core.h"
#include "util.h"
#include "stream.h"
#include "filters.h"

/* needed for CRC routines */
#include "lzma/C/7zCrc.h"

#define MAX_PATH_LEN 4096

static rzip_control base_control, local_control, *control;

static void usage(bool compat)
{
	print_output("lrz%s version %s\n", compat ? "" : "ip", PACKAGE_VERSION);
	print_output("Copyright (C) Con Kolivas 2006-2026\n");
	print_output("Based on rzip ");
	print_output("Copyright (C) Andrew Tridgell 1998-2003\n\n");
	print_output("Usage: lrz%s [options] <file...>\n", compat ? "" : "ip");
	print_output("General options:\n");
	if (compat) {
		print_output("	-c, --stdout		output to STDOUT\n");
		print_output("	-C, --check		check integrity of file written on decompression\n");
	} else
		print_output("	-c, -C, --check		check integrity of file written on decompression\n");
	print_output("	-d, --decompress	decompress\n");
	print_output("	-e, --encrypt[=password] password protected encryption on compression\n");
	print_output("				default: AES-256-GCM + PBKDF2 (not 0.6-readable)\n");
	print_output("	--legacy-encrypt	with -e, write 0.6-compatible AES-128-CBC (weaker)\n");
	print_output("	--passphrase-file=FILE	as -e, reading the password from the first line of FILE\n");
	print_output("	-h, -?, --help		show help\n");
	print_output("	-H, --hash		display md5 hash integrity information\n");
	print_output("	-i, --info		show compressed file information\n");
	if (compat) {
		print_output("	-L, --license		display software version and license\n");
		print_output("	-P, --progress		show compression progress\n");
	} else {
		print_output("	-q, --quiet		don't show compression progress\n");
		print_output("	-Q, --very-quiet	don't show any output\n");
	}
	print_output("	-r, --recursive		operate recursively on directories\n");
	print_output("	-t, --test		test compressed file integrity\n");
	print_output("	-v[v%s], --verbose	Increase verbosity\n", compat ? "v" : "");
	print_output("	-V, --version		show version\n");
	print_output("Options affecting output:\n");
	if (!compat)
		print_output("	-D, --delete		delete existing files\n");
	print_output("	-f, --force		force overwrite of any existing files\n");
	if (compat)
		print_output("	-k, --keep		don't delete source files on de/compression\n");
	print_output("	-K, --keep-broken	keep broken or damaged output files\n");
	print_output("	-o, --outfile filename	specify the output file name and/or path\n");
	print_output("	-O, --outdir directory	specify the output directory when -o is not used\n");
	print_output("	-S, --suffix suffix	specify compressed suffix (default '.lrz')\n");
	print_output("Options affecting compression:\n");
	print_output("	--lzma			lzma compression (default)\n");
	print_output("	-b, --bzip2		bzip2 compression\n");
	print_output("	-g, --gzip		gzip compression using zlib\n");
	print_output("	-l, --lzo		lzo compression (ultra fast)\n");
	print_output("	-n, --no-compress	no backend compression - prepare for other compressor\n");
	print_output("	-z, --zpaq		zpaq compression (best, extreme compression, extremely slow)\n");
	print_output("Low level options:\n");
	if (compat) {
		print_output("	-1 .. -9		set lzma/bzip2/gzip compression level (1-9, default 7)\n");
		print_output("	--fast			alias for -1\n");
		print_output("	--best			alias for -9\n");
	}
	if (!compat)
		print_output("	-L, --level level	set lzma/bzip2/gzip compression level (1-9, default 7)\n");
	print_output("	-N, --nice-level value	Set nice value to value (default %d)\n", compat ? 0 : 19);
	print_output("	-p, --threads value	Set processor count to override number of threads\n");
	print_output("	-m, --maxram size	Set maximum available ram in hundreds of MB\n");
	print_output("				overrides detected amount of available ram\n");
	print_output("	-T, --threshold		Disable LZ4 compressibility testing\n");
	print_output("	    --filter[=TYPE]	Reversible prefilter on lzma blocks. TYPE is auto (default),\n");
	print_output("				x86, arm64, delta1 .. delta4, or none. auto trial\n");
	print_output("				compresses a sample of each block and picks the winner\n");
	print_output("	-u, --ultra		Maximum compression modifier: single block per stream,\n");
	print_output("				largest dictionaries, automatic prefilters. Much slower,\n");
	print_output("				best possible ratio\n");
	print_output("	-U, --unlimited		Use unlimited window size beyond ramsize (potentially much slower)\n");
	print_output("	-w, --window size	maximum compression window in hundreds of MB\n");
	print_output("				default chosen by heuristic dependent on ram and chosen compression\n");
	print_output("\nLRZIP=NOCONFIG environment variable setting can be used to bypass lrzip.conf.\n");
	print_output("TMP environment variable will be used for storage of temporary files when needed.\n");
	print_output("TMPDIR may also be stored in lrzip.conf file.\n");
	print_output("\nIf no filenames or \"-\" is specified, stdin/out will be used.\n");

}

static void license(void)
{
	print_output("lrz version %s\n", PACKAGE_VERSION);
	print_output("Copyright (C) Con Kolivas 2006-2026\n");
	print_output("Based on rzip ");
	print_output("Copyright (C) Andrew Tridgell 1998-2003\n\n");
	print_output("This is free software.  You may redistribute copies of it under the terms of\n");
	print_output("the GNU General Public License <http://www.gnu.org/licenses/gpl.html>.\n");
	print_output("There is NO WARRANTY, to the extent permitted by law.\n");
}

static void sighandler(int sig __UNUSED__)
{
	signal(sig, SIG_IGN);
	signal(SIGTERM, SIG_IGN);
	signal(SIGTTIN, SIG_IGN);
	signal(SIGTTOU, SIG_IGN);
	signal_exit(&local_control);
}

static void show_summary(void)
{
	/* OK, if verbosity set, print summary of options selected */
	if (!INFO) {
		if (!TEST_ONLY)
			print_verbose("The following options are in effect for this %s.\n",
				      DECOMPRESS ? "DECOMPRESSION" : "COMPRESSION");
		print_verbose("Threading is %s. Number of CPUs available detected: %d\n", control->threads > 1? "ENABLED" : "DISABLED",
			      control->threads);
		print_verbose("Detected %"PRId64" bytes ram\n", control->ramsize);
		print_verbose("Compression level %d\n", control->compression_level);
		print_verbose("Nice Value: %d\n", control->nice_val);
		print_verbose("Show Progress\n");
		print_maxverbose("Max ");
		print_verbose("Verbose\n");
		if (FORCE_REPLACE)
			print_verbose("Overwrite Files\n");
		if (!KEEP_FILES)
			print_verbose("Remove input files on completion\n");
		if (control->outdir)
			print_verbose("Output Directory Specified: %s\n", control->outdir);
		else if (control->outname)
			print_verbose("Output Filename Specified: %s\n", control->outname);
		if (TEST_ONLY)
			print_verbose("Test file integrity\n");
		if (control->tmpdir)
			print_verbose("Temporary Directory set as: %s\n", control->tmpdir);

		/* show compression options */
		if (!DECOMPRESS && !TEST_ONLY) {
			print_verbose("Compression mode is: ");
			if (LZMA_COMPRESS)
				print_verbose("LZMA. LZ4 Compressibility testing %s\n", (LZ4_TEST? "enabled" : "disabled"));
			else if (LZO_COMPRESS)
				print_verbose("LZO\n");
			else if (BZIP2_COMPRESS)
				print_verbose("BZIP2. LZ4 Compressibility testing %s\n", (LZ4_TEST? "enabled" : "disabled"));
			else if (ZLIB_COMPRESS)
				print_verbose("GZIP\n");
			else if (ZPAQ_COMPRESS)
				print_verbose("ZPAQ. LZ4 Compressibility testing %s\n", (LZ4_TEST? "enabled" : "disabled"));
			else if (NO_COMPRESS)
				print_verbose("RZIP pre-processing only\n");
			if (control->window)
				print_verbose("Compression Window: %"PRId64" = %lldMB\n", control->window, control->window * 100ull);
			/* show heuristically computed window size */
			if (!control->window && !UNLIMITED) {
				i64 temp_chunk, temp_window;

				if (STDOUT || STDIN)
					temp_chunk = control->maxram;
				else
					temp_chunk = control->ramsize * 2 / 3;
				temp_window = temp_chunk / (100 * 1024 * 1024);
				print_verbose("Heuristically Computed Compression Window: %"PRId64" = %lldMB\n", temp_window, temp_window * 100ull);
			}
			if (UNLIMITED)
				print_verbose("Using Unlimited Window size\n");
		}
		if (!DECOMPRESS && !TEST_ONLY)
			print_maxverbose("Storage time in seconds %"PRId64"\n", control->secs);
		if (ENCRYPT)
			print_maxverbose("Encryption hash loops %"PRId64"\n", control->encloops);
	}
}

static struct option long_options[] = {
	{"bzip2",	no_argument,	0,	'b'}, /* 0 */
	{"check",	no_argument,	0,	'c'},
	{"check",	no_argument,	0,	'C'},
	{"decompress",	no_argument,	0,	'd'},
	{"delete",	no_argument,	0,	'D'},
	{"encrypt",	optional_argument,	0,	'e'}, /* 5 */
	{"legacy-encrypt",	no_argument,	0,	'E'},
	{"filter",	optional_argument,	0,	'F'},
	{"force",	no_argument,	0,	'f'},
	{"gzip",	no_argument,	0,	'g'},
	{"help",	no_argument,	0,	'h'},
	{"hash",	no_argument,	0,	'H'},
	{"info",	no_argument,	0,	'i'}, /* 10 */
	{"keep-broken",	no_argument,	0,	'k'},
	{"keep-broken",	no_argument,	0,	'K'},
	{"lzo",		no_argument,	0,	'l'},
	{"lzma",       	no_argument,	0,	'/'},
	{"level",	optional_argument,	0,	'L'}, /* 15 */
	{"license",	no_argument,	0,	'L'},
	{"maxram",	required_argument,	0,	'm'},
	{"no-compress",	no_argument,	0,	'n'},
	{"nice-level",	required_argument,	0,	'N'},
	{"outfile",	required_argument,	0,	'o'},
	{"outdir",	required_argument,	0,	'O'}, /* 20 */
	{"threads",	required_argument,	0,	'p'},
	{"progress",	no_argument,	0,	'P'},
	{"quiet",	no_argument,	0,	'q'},
	{"very-quiet",	no_argument,	0,	'Q'},
	{"recursive",	no_argument,	0,	'r'},
	{"suffix",	required_argument,	0,	'S'},
	{"test",	no_argument,	0,	't'},  /* 25 */
	{"threshold",	required_argument,	0,	'T'},
	{"ultra",	no_argument,	0,	'u'},
	{"unlimited",	no_argument,	0,	'U'},
	{"verbose",	no_argument,	0,	'v'},
	{"version",	no_argument,	0,	'V'},
	{"window",	required_argument,	0,	'w'},  /* 30 */
	{"zpaq",	no_argument,	0,	'z'},
	{"fast",	no_argument,	0,	'1'},
	{"best",	no_argument,	0,	'9'},
	{"passphrase-file",	required_argument,	0,	'G'},
	{0,	0,	0,	0},
};

/* Parse a whole decimal argument within [min_val, max_val] before it is
 * stored in a narrower field, so out of range values cannot wrap. */
static long parse_long_range(rzip_control *control __UNUSED__, const char *arg,
			     long min_val, long max_val, const char *name)
{
	char *endptr;
	long val;

	errno = 0;
	val = strtol(arg, &endptr, 10);
	if (unlikely(errno == ERANGE || endptr == arg || *endptr ||
		     val < min_val || val > max_val))
		failure("Invalid %s '%s' (must be %ld...%ld)\n", name, arg, min_val, max_val);
	return val;
}

/* control->passphrase is always a locked PASS_LEN buffer of our own, so
 * it can be wiped on the way out however the password was supplied. */
static char *alloc_passphrase(rzip_control *control)
{
	char *pass;

	pass = calloc(PASS_LEN, 1);
	if (unlikely(!pass))
		fatal("Failed to allocate passphrase buffer\n");
	mlock(pass, PASS_LEN);
	return pass;
}

static void clear_passphrase(rzip_control *control)
{
	char *pass = control->passphrase;

	if (!pass)
		return;
	/* The signal handler wipes through local_control's copy, so let go
	 * of every copy before the memory is freed */
	control->passphrase = local_control.passphrase = NULL;
	lrz_secure_wipe(pass, PASS_LEN);
	munlock(pass, PASS_LEN);
	dealloc(pass);
}

/* Read a password from the first line of path for --passphrase-file.
 * Read it a byte at a time straight into locked memory, so no stdio
 * buffer keeps a copy and nothing past the first line is read. It is
 * cut at the same length as a typed or --encrypt password. */
static char *read_passphrase_file(rzip_control *control, const char *path)
{
	size_t len = 0;
	ssize_t ret;
	char *pass;
	int fd;

	pass = alloc_passphrase(control);
	fd = open(path, O_RDONLY);
	if (unlikely(fd == -1))
		fatal("Failed to open passphrase file %s\n", path);
	while (len < PASS_LEN - SALT_LEN - 1) {
		ret = read(fd, pass + len, 1);
		if (ret == -1 && errno == EINTR)
			continue;
		if (unlikely(ret == -1)) {
			lrz_secure_wipe(pass, PASS_LEN);
			fatal("Failed to read passphrase file %s\n", path);
		}
		if (!ret || pass[len] == '\n')
			break;
		len++;
	}
	close(fd);
	pass[len] = '\0';
	while (len && pass[len - 1] == '\r')
		pass[--len] = '\0';
	if (unlikely(!len))
		failure("Empty passphrase in %s\n", path);
	return pass;
}

static void set_stdout(struct rzip_control *control)
{
	control->flags |= FLAG_STDOUT;
	control->outFILE = stdout;
	control->msgout = stderr;
	register_outputfile(control, control->msgout);
}

/* Recursively enter all directories, adding all regular files to the dirlist array */
static void recurse_dirlist(char *indir, char **dirlist, size_t *entries)
{
	struct stat istat;
	struct dirent *dp;
	char *fname;
	DIR *dirp;

	/* A tree can nest up to MAX_PATH_LEN / 2 deep, a frame per level,
	 * so keep the path buffer off the stack */
	fname = malloc(MAX_PATH_LEN);
	if (unlikely(!fname))
		failure("Unable to allocate path buffer\n");
	dirp = opendir(indir);
	if (unlikely(!dirp))
		failure("Unable to open directory %s\n", indir);
	while ((dp = readdir(dirp)) != NULL) {
		char *new_dirlist;
		int len;

		if (!strcmp(dp->d_name, ".") || !strcmp(dp->d_name, ".."))
			continue;
		len = snprintf(fname, MAX_PATH_LEN, "%s/%s", indir, dp->d_name);
		if (unlikely(len < 0 || len >= MAX_PATH_LEN))
			failure("Path is too long: %s/%s\n", indir, dp->d_name);
		/* lstat: following symlinks could loop forever or pull in
		 * (and with -D delete) files outside the tree */
		if (unlikely(lstat(fname, &istat)))
			failure("Unable to stat file %s\n", fname);
		if (S_ISLNK(istat.st_mode)) {
			print_err("Skipping symbolic link %s\n", fname);
			continue;
		}
		if (S_ISDIR(istat.st_mode)) {
			recurse_dirlist(fname, dirlist, entries);
			continue;
		}
		if (!S_ISREG(istat.st_mode)) {
			print_err("Not regular file %s\n", fname);
			continue;
		}
		print_maxverbose("Added file %s\n", fname);
		if (unlikely(*entries >= SIZE_MAX / MAX_PATH_LEN))
			failure("Directory list is too large\n");
		new_dirlist = realloc(*dirlist, MAX_PATH_LEN * (*entries + 1));
		if (unlikely(!new_dirlist))
			failure("Unable to grow recursive directory list\n");
		*dirlist = new_dirlist;
		strcpy(*dirlist + MAX_PATH_LEN * *entries, fname);
		++*entries;
	}
	closedir(dirp);
	free(fname);
}

static const char *loptions = "bcCdDefghHiKlL:nN:o:O:p:PqQrS:tTuUm:vVw:z?";
static const char *coptions = "bcCdefghHikKlLnN:o:O:p:PrS:tTuUm:vVw:z?123456789";

int main(int argc, char *argv[])
{
	bool lrzcat = false, compat = false, recurse = false;
	bool options_file = false, conf_file_compression_set = false; /* for environment and tracking of compression setting */
	struct timeval start_time, end_time;
	struct sigaction handler;
	double seconds,total_time; // for timers
	bool nice_set = false, threads_set = false, filter_set = false;
	int c, i;
	int hours,minutes;
	extern int optind;
	char *eptr, *av; /* for environment */

        control = &base_control;

	initialise_control(control);

	av = basename(argv[0]);
	control->flags |= FLAG_OUTPUT;
	if (!strcmp(av, "lrunzip"))
		control->flags |= FLAG_DECOMPRESS;
	else if (!strcmp(av, "lrzcat")) {
		control->flags |= FLAG_DECOMPRESS | FLAG_STDOUT;
		lrzcat = true;
	} else if (!strcmp(av, "lrz")) {
		/* Called in gzip compatible command line mode */
		control->flags &= ~FLAG_SHOW_PROGRESS;
		control->flags &= ~FLAG_KEEP_FILES;
		compat = true;
		/* Find the entries by option rather than by index, which
		 * goes stale whenever options are added. */
		for (i = 0; long_options[i].name; i++) {
			if (long_options[i].val == 'c')
				long_options[i].name = "stdout";
			else if (long_options[i].val == 'k')
				long_options[i].name = "keep";
		}
	}

	/* generate crc table */
	CrcGenerateTable();

	/* Get Preloaded Defaults from lrzip.conf
	 * Look in $HOME/.lrzip/, then /etc/lrzip.
	 * If LRZIP=NOCONFIG is set, then ignore config
	 * If lrzip.conf sets a compression mode, options_file will be true.
	 * This will allow for a test to permit an override of compression mode.
	 * If there is an override, then all compression settings will be reset
	 * and command line switches will prevail, including for --lzma.
	 */
	eptr = getenv("LRZIP");
	if (eptr == NULL)
		options_file = read_config(control);
	else if (!strstr(eptr,"NOCONFIG"))
		options_file = read_config(control);
	if (options_file && (control->flags & FLAG_NOT_LZMA))		/* if some compression set in lrzip.conf    */
		conf_file_compression_set = true;			/* need this to allow command line override */

	while ((c = getopt_long(argc, argv, compat ? coptions : loptions, long_options, &i)) != -1) {
		switch (c) {
		case 'b':
		case 'g':
		case 'l':
		case 'n':
		case 'z':
			/* If some compression was chosen in lrzip.conf, allow this one time
			 * because conf_file_compression_set will be true
			 */
			if ((control->flags & FLAG_NOT_LZMA) && conf_file_compression_set == false)
				failure("Can only use one of -l, -b, -g, -z or -n\n");
			/* Select Compression Mode */
			control->flags &= ~FLAG_NOT_LZMA; /* must clear all compressions first */
			if (c == 'b')
				control->flags |= FLAG_BZIP2_COMPRESS;
			else if (c == 'g')
				control->flags |= FLAG_ZLIB_COMPRESS;
			else if (c == 'l')
				control->flags |= FLAG_LZO_COMPRESS;
			else if (c == 'n')
				control->flags |= FLAG_NO_COMPRESS;
			else if (c == 'z')
				control->flags |= FLAG_ZPAQ_COMPRESS;
			/* now FLAG_NOT_LZMA will evaluate as true */
			conf_file_compression_set = false;
			break;
		case '/':							/* LZMA Compress selected */
			control->flags &= ~FLAG_NOT_LZMA;			/* clear alternate compression flags */
			break;
		case 'c':
			if (compat) {
				control->flags |= FLAG_KEEP_FILES;
				set_stdout(control);
				break;
			}
			/* FALLTHRU */
		case 'C':
			control->flags |= FLAG_CHECK;
			control->flags |= FLAG_HASH;
			break;
		case 'd':
			control->flags |= FLAG_DECOMPRESS;
			break;
		case 'D':
			control->flags &= ~FLAG_KEEP_FILES;
			break;
		case 'e':
			/* On compress: default modern AEAD (magic[22]=3).
			 * --legacy-encrypt → 0.6 AES-128-CBC (magic[22]=1).
			 * On decompress/test: only supplies the password;
			 * ENCRYPT* flags come from archive magic. */
			clear_passphrase(control);
			if (optarg) {
				control->passphrase = alloc_passphrase(control);
				strncpy(control->passphrase, optarg, PASS_LEN - SALT_LEN - 1);
			}
			control->flags |= FLAG_ENCRYPT;
			if (!ENCRYPT_LEGACY)
				control->flags |= FLAG_ENCRYPT_AEAD;
			break;
		case 'E':
			control->flags |= FLAG_ENCRYPT_LEGACY;
			control->flags &= ~FLAG_ENCRYPT_AEAD;
			break;
		case 'G':
			/* Like --encrypt=PASSWORD without putting the password
			 * on the command line where other users can see it. */
			clear_passphrase(control);
			control->passphrase = read_passphrase_file(control, optarg);
			control->flags |= FLAG_ENCRYPT;
			if (!ENCRYPT_LEGACY)
				control->flags |= FLAG_ENCRYPT_AEAD;
			break;
		case 'f':
			control->flags |= FLAG_FORCE_REPLACE;
			break;
		case 'F':							/* --filter, long option only */
			if (!optarg || !strcmp(optarg, "auto"))
				control->filter_mode = -1;
			else if (!strcmp(optarg, "none"))
				control->filter_mode = 0;
			else if (!strcmp(optarg, "x86"))
				control->filter_mode = LRZ_FILTER_X86;
			else if (!strcmp(optarg, "arm64"))
				control->filter_mode = LRZ_FILTER_ARM64;
			else if (!strncmp(optarg, "delta", 5) && strlen(optarg) == 6 &&
				 optarg[5] >= '1' && optarg[5] <= '4')
				control->filter_mode = LRZ_FILTER_DELTA1 + optarg[5] - '1';
			else
				failure("Invalid --filter type '%s': use auto, x86, arm64, delta1 .. delta4 or none\n", optarg);
			filter_set = true;
			break;
		case 'h':
			usage(compat);
			exit(LRZIP_EXIT_SUCCESS);
			break;
		case 'H':
			control->flags |= FLAG_HASH;
			break;
		case 'i':
			control->flags |= FLAG_INFO;
			control->flags &= ~FLAG_DECOMPRESS;
			break;
		case 'k':
			if (compat) {
				control->flags |= FLAG_KEEP_FILES;
				break;
			}
			/* FALLTHRU */
		case 'K':
			control->flags |= FLAG_KEEP_BROKEN;
			break;
		case 'L':
			if (compat) {
				license();
				exit(LRZIP_EXIT_SUCCESS);
			}
			if (!optarg)
				failure("No level specified with -L\n");
			control->compression_level = parse_long_range(control, optarg, 1, 9,
								       "compression level");
			break;
		case 'm':
			/* A ramsize of 0 or less would disable the maxram
			 * bound on allocations sized from archive data. */
			control->ramsize = (i64)parse_long_range(control, optarg, 1,
					   INT64_MAX / (1024 * 1024 * 100), "ramsize") * 1024 * 1024 * 100;
			break;
		case 'N':
			nice_set = true;
			control->nice_val = parse_long_range(control, optarg, PRIO_MIN, PRIO_MAX,
							     "nice value");
			break;
		case 'o':
			if (control->outdir)
				failure("Cannot have -o and -O together\n");
			if (unlikely(STDOUT))
				failure("Cannot specify an output filename when outputting to stdout\n");
			control->outname = optarg;
			control->suffix = "";
			break;
		case 'O':
			if (control->outname)	/* can't mix -o and -O */
				failure("Cannot have options -o and -O together\n");
			if (unlikely(STDOUT))
				failure("Cannot specify an output directory when outputting to stdout\n");
			if (unlikely(!*optarg))
				failure("Output directory cannot be empty\n");
			dealloc(control->outdir);
			control->outdir = malloc(strlen(optarg) + 2);
			if (control->outdir == NULL)
				fatal("Failed to allocate for outdir\n");
			strcpy(control->outdir,optarg);
			if (strcmp(optarg+strlen(optarg) - 1, "/")) 	/* need a trailing slash */
				strcat(control->outdir, "/");
			break;
		case 'p':
			/* Bounded so thread counts and arrays sized from them
			 * cannot overflow int */
			control->threads = parse_long_range(control, optarg, 1, 4096, "number of threads");
			threads_set = true;
			break;
		case 'P':
			control->flags |= FLAG_SHOW_PROGRESS;
			break;
		case 'q':
			control->flags &= ~FLAG_SHOW_PROGRESS;
			break;
		case 'Q':
			control->flags &= ~FLAG_SHOW_PROGRESS;
			control->flags &= ~FLAG_OUTPUT;
			break;
		case 'r':
			recurse = true;
			break;
		case 'S':
			if (control->outname)
				failure("Specified output filename already, can't specify an extension.\n");
			if (unlikely(STDOUT))
				failure("Cannot specify a filename suffix when outputting to stdout\n");
			control->suffix = optarg;
			break;
		case 't':
			if (control->outname)
				failure("Cannot specify an output file name when just testing.\n");
			if (compat)
				control->flags |= FLAG_KEEP_FILES;
			if (!KEEP_FILES)
				failure("Doubt that you want to delete a file when just testing.\n");
			control->flags |= FLAG_TEST_ONLY;
			break;
		case 'T':
			control->flags &= ~FLAG_THRESHOLD;
			break;
		case 'u':
			control->flags |= FLAG_ULTRA;
			break;
		case 'U':
			control->flags |= FLAG_UNLIMITED;
			break;
		case 'v':
			/* set verbosity flag */
			if (!(control->flags & FLAG_SHOW_PROGRESS))
				control->flags |= FLAG_SHOW_PROGRESS;
			else if (!(control->flags & FLAG_VERBOSITY) && !(control->flags & FLAG_VERBOSITY_MAX))
				control->flags |= FLAG_VERBOSITY;
			else if ((control->flags & FLAG_VERBOSITY)) {
				control->flags &= ~FLAG_VERBOSITY;
				control->flags |= FLAG_VERBOSITY_MAX;
			}
			break;
		case 'V':
			control->msgout = stdout;
			print_output("lrzip version %s\n", PACKAGE_VERSION);
			exit(LRZIP_EXIT_SUCCESS);
			break;
		case 'w':
			/* Window is in units of 100MB */
			control->window = parse_long_range(control, optarg, 1,
							   INT64_MAX / (100 * 1024 * 1024), "window size");
			break;
		case '1':
		case '2':
		case '3':
		case '4':
		case '5':
		case '6':
		case '7':
		case '8':
		case '9':
			control->compression_level = c - '0';
			break;
		default:
			usage(compat);
			return LRZIP_EXIT_USAGE;
		}
	}

	if (compat && !SHOW_PROGRESS)
		control->flags &= ~FLAG_OUTPUT;

	argc -= optind;
	argv += optind;

	if (control->outname) {
		if (argc > 1)
			failure("Cannot specify output filename with more than 1 file\n");
		if (recurse)
			failure("Cannot specify output filename with recursive\n");
	}

	if (INFO && !SHOW_OUTPUT)
		failure("Cannot show info and have no output.\n");

	if (ENCRYPT_LEGACY && !ENCRYPT)
		failure("--legacy-encrypt requires -e / --encrypt\n");
	if (ENCRYPT && ENCRYPT_LEGACY)
		control->flags &= ~FLAG_ENCRYPT_AEAD;
	else if (ENCRYPT && !ENCRYPT_AEAD && !ENCRYPT_LEGACY)
		control->flags |= FLAG_ENCRYPT_AEAD;

	/* -e / --encrypt on decompress/test/info only provides the passphrase.
	 * Whether the stream is encrypted (and mode) comes from magic. */
	if (DECOMPRESS || TEST_ONLY || INFO) {
		if (ENCRYPT && !INFO)
			control->decrypt_requested = true;
		control->flags &= ~(FLAG_ENCRYPT | FLAG_ENCRYPT_AEAD | FLAG_ENCRYPT_LEGACY);
	}

	if (VERBOSE && !SHOW_PROGRESS) {
		print_err("Cannot have -v and -q options. -v wins.\n");
		control->flags |= FLAG_SHOW_PROGRESS;
	}

	if (UNLIMITED && control->window) {
		print_err("If -U used, cannot specify a window size with -w.\n");
		control->window = 0;
	}

	if (argc < 1)
		control->flags |= FLAG_STDIN;

	if (UNLIMITED && STDIN) {
		print_err("Cannot have -U and stdin, unlimited mode disabled.\n");
		control->flags &= ~FLAG_UNLIMITED;
	}

	/* --ultra is maximum compression: compress each stream as a single
	 * large block with a dictionary sized to ram instead of splitting
	 * chunks into one block per thread, since independently compressed
	 * blocks cost ratio. Parallelism is sacrificed deliberately; -p can
	 * still force multiple threads. */
	if (ULTRA && (LZMA_COMPRESS || ZPAQ_COMPRESS) && !threads_set &&
	    !(DECOMPRESS || TEST_ONLY || INFO)) {
		control->threads = 1;
		print_verbose("Ultra maximum compression: using single block per stream\n");
	}

	/* Maximum compression also means the automatic prefilters, unless
	 * the user chose explicitly; --filter=none restores plain lzma
	 * blocks under -u. */
	if (ULTRA && LZMA_COMPRESS && !filter_set &&
	    !(DECOMPRESS || TEST_ONLY || INFO)) {
		control->filter_mode = -1;
		print_verbose("Ultra maximum compression: enabling automatic prefilters\n");
	}

	/* The prefilters are only wired into the lzma back end; they are
	 * chosen per block and recorded in the block type byte. */
	if (control->filter_mode && !(DECOMPRESS || TEST_ONLY || INFO) && !LZMA_COMPRESS)
		failure("--filter only works with the lzma back end\n");

	setup_overhead(control);

	/* Set the main nice value to half that of the backend threads since
	 * the rzip stage is usually the rate limiting step */
	control->current_priority = getpriority(PRIO_PROCESS, 0);
	if (nice_set) {
		if (!NO_COMPRESS) {
			/* If niceness can't be set. just reset process priority */
			if (unlikely(setpriority(PRIO_PROCESS, 0, control->nice_val/2) == -1)) {
				print_err("Warning, unable to set nice value %d...Resetting to %d\n",
					control->nice_val, control->current_priority);
				setpriority(PRIO_PROCESS, 0, (control->nice_val=control->current_priority));
			}
		} else {
			if (unlikely(setpriority(PRIO_PROCESS, 0, control->nice_val) == -1)) {
				print_err("Warning, unable to set nice value %d...Resetting to %d\n",
					control->nice_val, control->current_priority);
				setpriority(PRIO_PROCESS, 0, (control->nice_val=control->current_priority));
			}
		}
	}

	/* One extra iteration for the case of no parameters means we will default to stdin/out */
	for (i = 0; i <= argc; i++) {
		char *dirlist = NULL, *infile = NULL;
		size_t direntries = 0, curentry = 0;

		if (i < argc)
			infile = argv[i];
		else if (!(i == 0 && STDIN))
			break;
		if (infile) {
			if ((strcmp(infile, "-") == 0))
				control->flags |= FLAG_STDIN;
			else {
				bool isdir = false;
				struct stat istat;

				if (unlikely(stat(infile, &istat)))
					failure("Failed to stat %s\n", infile);
				isdir = S_ISDIR(istat.st_mode);
				if (!recurse && (isdir || !S_ISREG(istat.st_mode))) {
					failure("lrzip only works directly on regular FILES.\n"
					"Use -r recursive, lrztar or pipe through tar for compressing directories.\n");
				}
				if (recurse && !isdir)
					failure("%s not a directory, -r recursive needs a directory\n", infile);
			}
		}

		if (recurse) {
			if (unlikely(STDIN || STDOUT))
				failure("Cannot use -r recursive with STDIO\n");
			recurse_dirlist(infile, &dirlist, &direntries);
		}

		if (INFO && STDIN)
			failure("Will not get file info from STDIN\n");
recursion:
		if (recurse) {
			if (curentry >= direntries) {
				infile = NULL;
				continue;
			}
			infile = dirlist + MAX_PATH_LEN * curentry++;
		}
		control->infile = infile;

		/* If no output filename is specified, and we're using
		 * stdin, use stdout */
		if ((control->outname && (strcmp(control->outname, "-") == 0)) ||
		    (!control->outname && STDIN) || lrzcat)
				set_stdout(control);

		if (lrzcat) {
			control->msgout = stderr;
			control->outFILE = stdout;
			register_outputfile(control, control->msgout);
		}

		if (!STDOUT) {
			control->msgout = stdout;
			register_outputfile(control, control->msgout);
		}

		if (STDIN)
			control->inFILE = stdin;

		/* Implement signal handler only once flags are set */
		sigemptyset(&handler.sa_mask);
		handler.sa_flags = 0;
		handler.sa_handler = &sighandler;
		sigaction(SIGTERM, &handler, 0);
		sigaction(SIGINT, &handler, 0);

		if (!FORCE_REPLACE) {
			if (STDIN && isatty(fileno((FILE *)stdin))) {
				print_err("Will not read stdin from a terminal. Use -f to override.\n");
				usage(compat);
				exit(LRZIP_EXIT_FAILURE);
			}
			if (!TEST_ONLY && STDOUT && isatty(fileno((FILE *)stdout)) && !compat) {
				print_err("Will not write stdout to a terminal. Use -f to override.\n");
				usage(compat);
				exit(LRZIP_EXIT_FAILURE);
			}
		}

		if (CHECK_FILE) {
			if (!DECOMPRESS) {
				print_err("Can only check file written on decompression.\n");
				control->flags &= ~FLAG_CHECK;
			} else if (STDOUT) {
				print_err("Can't check file written when writing to stdout. Checking disabled.\n");
				control->flags &= ~FLAG_CHECK;
			} else if (TEST_ONLY) {
				print_err("No file is written when testing. Checking disabled.\n");
				control->flags &= ~FLAG_CHECK;
			}
		}

		setup_ram(control);
		show_summary();

		gettimeofday(&start_time, NULL);

		{
			bool ok;

			memcpy(&local_control, &base_control, sizeof(rzip_control));
			/* A copied pthread mutex is not a usable mutex */
			if (unlikely(!init_mutex(&local_control, &local_control.control_lock)))
				exit(LRZIP_EXIT_FAILURE);
			if (DECOMPRESS || TEST_ONLY)
				ok = decompress_file(&local_control);
			else if (INFO)
				ok = get_fileinfo(&local_control);
			else
				ok = compress_file(&local_control);
			pthread_mutex_destroy(&local_control.control_lock);

			/* Fatal paths already exit via fatal_exit(); soft failures
			 * return false and must still fail the process. */
			if (!ok) {
				clear_passphrase(&base_control);
				exit(LRZIP_EXIT_FAILURE);
			}
		}

		/* compute total time */
		gettimeofday(&end_time, NULL);
		total_time = (end_time.tv_sec + (double)end_time.tv_usec / 1000000) -
			      (start_time.tv_sec + (double)start_time.tv_usec / 1000000);
		hours = (int)total_time / 3600;
		minutes = (int)(total_time / 60) % 60;
		seconds = total_time - hours * 3600 - minutes * 60;
		if (!INFO)
			print_output("Total time: %02d:%02d:%05.2f\n", hours, minutes, seconds);
		if (recurse)
			goto recursion;
	}

	clear_passphrase(&base_control);
	return LRZIP_EXIT_SUCCESS;
}
