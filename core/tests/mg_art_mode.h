#ifndef MG_ART_MODE_H
#define MG_ART_MODE_H

/* mg_tests --art: Android 9's ART loaded as guest code and run on one class's main (mg_art_mode.c). */
int mg_art_mode(int argc, char **argv);
/* mg_tests --dex2oat: Android 9's dex2oat (libdex2oat.so) loaded as guest code and run on the arguments given. */
int mg_dex2oat_mode(int argc, char **argv);

#endif
