/*
 * The game's disc (port/include/port/disc.h): the image (port/disc_image.h), what is put over it and added to it, and
 * who looks on.
 */
#include <port/disc.h>

#include <string.h>

#include <port/disc_image.h>

static PortDiscImage image;
static const PortDiscWatch *watch; /* NULL: nothing looks on */
static const PortDiscOver *put_over; /* NULL: the image as it is */
static const PortDiscAddition *addition; /* NULL: the image alone */
static PortDiscCorrect correct_sector; /* NULL: the sectors as they are */

unsigned int port_disc_sectors(void) {
    return image.sectors;
}

unsigned int port_disc_end(void) {
    return image.sectors + (addition == NULL ? 0 : addition->sectors);
}

void port_disc_put_over(const PortDiscOver *over) {
    put_over = over;
}

void port_disc_add(const PortDiscAddition *added) {
    addition = added;
}

void port_disc_correct(PortDiscCorrect correct) {
    correct_sector = correct;
}

const char *port_disc_image(unsigned int *bytes) {
    *bytes = image.sector_bytes;
    return image.file == NULL ? "" : image.path;
}

void port_disc_watch(const PortDiscWatch *w) {
    watch = w;
}

int port_disc_open(const char *path) {
    return port_disc_image_open(&image, path);
}

/* a sector of the image's own */
static int read_own(unsigned int lba, unsigned char out[2340]) {
    int failed;

    if (watch != NULL) {
        watch->starts(lba);
    }
    failed = port_disc_image_read(&image, lba, out);
    if (watch != NULL) {
        watch->done();
    }
    if (failed == 0 && correct_sector != NULL) {
        correct_sector(lba, out + 12);
    }
    return failed;
}

int port_disc_read_raw(unsigned int lba, unsigned char out[2340]) {
    const unsigned char *data = NULL;

    if (image.file == NULL) {
        return -1;
    }
    if (lba == PORT_DISC_EMPTY_SECTOR) {
        port_disc_empty_data_sector(out);
        return 0;
    }
    if (lba < image.sectors) {
        return read_own(lba, out);
    }
    if (lba < port_disc_end()) {
        return addition->read_raw(lba - image.sectors, out);
    }
    if (put_over == NULL || !put_over->sector(lba, &data, &lba)) {
        return -1;
    }
    if (data != NULL) {
        port_disc_empty_data_sector(out);
        memcpy(out + 12, data, 2048);
        return 0;
    }
    return lba < image.sectors ? read_own(lba, out) : -1;
}

static int read_for_folders(void *disc, unsigned int lba, unsigned char out[2340]) {
    (void)disc;
    return port_disc_read_raw(lba, out);
}

int port_disc_find(const char *path, unsigned int *lba, unsigned int *size) {
    static const PortDiscSectors sectors = { read_for_folders, NULL };

    if (put_over != NULL && put_over->find(path, lba, size)) {
        return 0;
    }
    if (addition != NULL && addition->find(path, lba, size)) {
        *lba += image.sectors;
        return 0;
    }
    return port_iso_find(&sectors, path, lba, size);
}
