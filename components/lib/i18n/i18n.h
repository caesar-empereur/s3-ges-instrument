#ifndef I18N_H
#define I18N_H

#include "i18n-generated.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    I18N_LANGUAGE_ZH_CN = 0,
    I18N_LANGUAGE_EN,
    I18N_LANGUAGE_COUNT
} i18n_language_t;

void i18n_init(i18n_language_t language);
void i18n_set_language(i18n_language_t language);
i18n_language_t i18n_get_language(void);
const char * i18n_get(i18n_text_id_t text_id);

#ifdef __cplusplus
}
#endif

#endif
