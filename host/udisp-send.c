// SPDX-License-Identifier: MIT
// Host-side test frame sender for the iPhone 7 xfz1986 USB display.
// Finds 303a:2986, claims interface 0, and writes frames to the first
// bulk OUT endpoint.
//
//   udisp-send                 RGB565 750x1334 color bars (twice)
//   udisp-send -n 1            send once
//   udisp-send empty           color bars, then one empty frame
//   udisp-send frame.jpg       JPEG frame (type 3)
//
// The receiver drops the first bulk URB after ENABLE to synchronize, so the
// default repeat count is 2.

#include <getopt.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <libusb-1.0/libusb.h>

struct udisp_frame_header {
	uint16_t crc16;
	uint8_t type;
	uint8_t cmd;
	uint16_t x;
	uint16_t y;
	uint16_t width;
	uint16_t height;
	uint32_t frame_id:10;
	uint32_t payload_total:22;
} __attribute__((packed));

#define W 1080
#define H 1920
#define DEFAULT_REPEAT 2

static void usage(FILE *out)
{
	fprintf(out,
		"usage: udisp-send [-n COUNT] [empty|frame.jpg]\n"
		"\n"
		"  -n COUNT  send the main frame COUNT times (default %d)\n"
		"  empty     append one empty frame after the color bars\n"
		"  frame.jpg send a JPEG instead of RGB565 color bars\n",
		DEFAULT_REPEAT);
}

static int has_suffix(const char *s, const char *suffix)
{
	size_t sl = strlen(s);
	size_t xl = strlen(suffix);

	return sl >= xl && strcmp(s + sl - xl, suffix) == 0;
}

static int find_out_ep(libusb_device *dev, uint8_t *ep)
{
	struct libusb_config_descriptor *cfg;
	int r = libusb_get_active_config_descriptor(dev, &cfg);

	if (r)
		return r;
	for (int i = 0; i < cfg->bNumInterfaces; i++) {
		const struct libusb_interface *intf = &cfg->interface[i];
		for (int a = 0; a < intf->num_altsetting; a++) {
			const struct libusb_interface_descriptor *d =
				&intf->altsetting[a];
			if (d->bInterfaceNumber != 0)
				continue;
			for (int e = 0; e < d->bNumEndpoints; e++) {
				const struct libusb_endpoint_descriptor *ed =
					&d->endpoint[e];
				if ((ed->bEndpointAddress & LIBUSB_ENDPOINT_DIR_MASK) != 0)
					continue;
				if ((ed->bmAttributes & LIBUSB_TRANSFER_TYPE_MASK) !=
				    LIBUSB_TRANSFER_TYPE_BULK)
					continue;
				*ep = ed->bEndpointAddress;
				libusb_free_config_descriptor(cfg);
				return 0;
			}
		}
	}
	libusb_free_config_descriptor(cfg);
	return -1;
}

static uint8_t *make_rgb565(size_t *size)
{
	size_t payload = (size_t)W * H * 2;
	size_t total = sizeof(struct udisp_frame_header) + payload;
	uint8_t *buf = calloc(1, total);
	struct udisp_frame_header *fh;
	uint16_t *px;

	if (!buf)
		return NULL;
	fh = (void *)buf;
	px = (void *)(buf + sizeof(*fh));
	fh->type = 0;
	fh->width = W;
	fh->height = H;
	fh->payload_total = payload;

	for (int y = 0; y < H; y++) {
		for (int x = 0; x < W; x++) {
			int bar = x * 8 / W;
			uint8_t rr = 0, gg = 0, bb = 0;

			switch (bar) {
			case 0: rr = 255; break;
			case 1: gg = 255; break;
			case 2: bb = 255; break;
			case 3: rr = gg = 255; break;
			case 4: rr = bb = 255; break;
			case 5: gg = bb = 255; break;
			case 6: rr = gg = bb = 128; break;
			default: rr = gg = bb = 255; break;
			}
			if (y >= H / 3 && y < 2 * H / 3) {
				rr /= 2;
				gg /= 2;
				bb /= 2;
			} else if (y >= 2 * H / 3) {
				rr /= 4;
				gg /= 4;
				bb /= 4;
			}
			px[(size_t)y * W + x] =
				((rr & 0xf8) << 8) | ((gg & 0xfc) << 3) |
				(bb >> 3);
		}
	}
	*size = total;
	return buf;
}

static uint8_t *make_jpeg(const char *path, size_t *size)
{
	FILE *f = fopen(path, "rb");
	struct udisp_frame_header *fh;
	uint8_t *buf;
	long len;

	if (!f) {
		perror(path);
		return NULL;
	}
	if (fseek(f, 0, SEEK_END) != 0 || (len = ftell(f)) <= 0 ||
	    fseek(f, 0, SEEK_SET) != 0) {
		fprintf(stderr, "%s: cannot determine size\n", path);
		fclose(f);
		return NULL;
	}
	if ((unsigned long)len > 0x3fffffu) {
		fprintf(stderr, "%s: JPEG is larger than payload_total allows\n",
			path);
		fclose(f);
		return NULL;
	}
	buf = calloc(1, sizeof(*fh) + (size_t)len);
	if (!buf) {
		fclose(f);
		return NULL;
	}
	fh = (void *)buf;
	fh->type = 3;
	fh->width = W;
	fh->height = H;
	fh->payload_total = (uint32_t)len;
	if (fread(buf + sizeof(*fh), 1, (size_t)len, f) != (size_t)len) {
		fprintf(stderr, "%s: short read\n", path);
		free(buf);
		fclose(f);
		return NULL;
	}
	fclose(f);
	*size = sizeof(*fh) + (size_t)len;
	return buf;
}

int main(int argc, char **argv)
{
	libusb_device **list;
	libusb_device *dev = NULL;
	libusb_device_handle *h = NULL;
	ssize_t n;
	int r, opt, repeat = DEFAULT_REPEAT;
	int sent = 0, failed = 0;
	uint8_t ep = 0;
	uint8_t *buf;
	size_t total = 0;
	const char *arg = NULL;
	int want_empty = 0;

	while ((opt = getopt(argc, argv, "n:h")) != -1) {
		switch (opt) {
		case 'n':
			repeat = atoi(optarg);
			if (repeat < 1) {
				fprintf(stderr, "invalid repeat count: %s\n", optarg);
				return 2;
			}
			break;
		case 'h':
			usage(stdout);
			return 0;
		default:
			usage(stderr);
			return 2;
		}
	}
	if (optind < argc)
		arg = argv[optind++];
	if (optind < argc) {
		usage(stderr);
		return 2;
	}
	if (arg && !strcmp(arg, "empty"))
		want_empty = 1;
	else if (arg && !has_suffix(arg, ".jpg") && !has_suffix(arg, ".jpeg")) {
		usage(stderr);
		return 2;
	}

	if (arg && !want_empty)
		buf = make_jpeg(arg, &total);
	else
		buf = make_rgb565(&total);
	if (!buf)
		return 1;

	if (libusb_init(NULL) != 0) {
		fprintf(stderr, "libusb_init failed\n");
		return 1;
	}
	n = libusb_get_device_list(NULL, &list);
	if (n < 0)
		return 1;
	for (ssize_t i = 0; i < n; i++) {
		struct libusb_device_descriptor dd;

		if (libusb_get_device_descriptor(list[i], &dd))
			continue;
		if (dd.idVendor == 0x303a && dd.idProduct == 0x2986) {
			dev = list[i];
			break;
		}
	}
	if (!dev) {
		fprintf(stderr, "device 303a:2986 not found\n");
		failed = 1;
		goto out;
	}
	r = libusb_open(dev, &h);
	if (r) {
		fprintf(stderr, "open: %s\n", libusb_error_name(r));
		failed = 1;
		goto out;
	}
	r = libusb_claim_interface(h, 0);
	if (r) {
		fprintf(stderr, "claim interface 0: %s\n", libusb_error_name(r));
		if (r == LIBUSB_ERROR_BUSY)
			fprintf(stderr,
				"interface 0 is in use; unload xfz1986_udisp or stop the host display service\n");
		failed = 1;
		goto out;
	}
	r = find_out_ep(dev, &ep);
	if (r) {
		fprintf(stderr, "no bulk OUT endpoint on interface 0\n");
		failed = 1;
		goto out;
	}

	printf("device 303a:2986, interface 0, bulk OUT ep 0x%02x, %zu bytes\n",
	       ep, total);
	for (int i = 0; i < repeat; i++) {
		r = libusb_bulk_transfer(h, ep, buf, (int)total, &sent, 10000);
		printf("frame %d/%d: %s, sent=%d/%zu\n", i + 1, repeat,
		       r ? libusb_error_name(r) : "ok", sent, total);
		if (r) {
			failed = 1;
			break;
		}
	}

	if (want_empty && !failed) {
		struct udisp_frame_header empty = {0};

		empty.type = 0;
		r = libusb_bulk_transfer(h, ep, (void *)&empty, sizeof(empty),
					 &sent, 1000);
		printf("empty frame: %s, sent=%d\n",
		       r ? libusb_error_name(r) : "ok", sent);
		if (r)
			failed = 1;
	}

out:
	if (h)
		libusb_close(h);
	libusb_free_device_list(list, 1);
	libusb_exit(NULL);
	free(buf);
	return failed;
}
