#ifndef AVP360_CONTROLLER_OPTIONS_H
#define AVP360_CONTROLLER_OPTIONS_H
#ifdef __cplusplus
extern "C" {
#endif
int avp360_option(int profile, int slot);
void avp360_set_option(int profile, int slot, int value);
const char *avp360_button(int command);
void avp360_species(int species);
#ifdef __cplusplus
}
#endif
#endif
