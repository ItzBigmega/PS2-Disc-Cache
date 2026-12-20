/* The two folders of the plugin, shared by the copy plugin and by the overlay.
 *
 *  PS2DC_DATA  /dev_hdd0/plugins/ps2_disc_cache   what is installed with the plugin and what the person edits: the translations
 *                                                 (lang.txt), the list of titles (ps2disc_cache.titles), the sounds of the overlay
 *                                                 and the switch / setting files of the options (overlay.off, overlay.pos, ...).
 *  PS2DC_RUN   /dev_hdd0/tmp/ps2_disc_cache       what the plugin writes while it runs: the logs, the progress file the overlay
 *                                                 reads, the markers between the two modules and the crash markers.
 *
 * Nothing of the plugin is left loose in /dev_hdd0/tmp or in /dev_hdd0/plugins. The run folder is created by whichever module
 * starts first (ps2dc_dirs()). */
#ifndef PS2DC_PATHS_H
#define PS2DC_PATHS_H
#define PS2DC_DATA "/dev_hdd0/plugins/ps2_disc_cache"
#define PS2DC_RUN "/dev_hdd0/tmp/ps2_disc_cache"
static void ps2dc_dirs(void) {sysLv2FsMkdir(PS2DC_RUN,0777);}
#endif
