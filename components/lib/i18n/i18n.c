#include "i18n.h"

#include <stddef.h>

static i18n_language_t current_language = I18N_LANGUAGE_ZH_CN;

void i18n_init(i18n_language_t language)
{
    i18n_set_language(language);
}

void i18n_set_language(i18n_language_t language)
{
    if(language >= I18N_LANGUAGE_ZH_CN && language < I18N_LANGUAGE_COUNT) {
        current_language = language;
    }
}

i18n_language_t i18n_get_language(void)
{
    return current_language;
}

const char * i18n_get(i18n_text_id_t text_id)
{
    if(text_id < 0 || text_id >= I18N_TEXT_COUNT) {
        return "";
    }

    const char * text = i18n_translations[current_language][text_id];
    if(text == NULL) {
        text = i18n_translations[I18N_LANGUAGE_ZH_CN][text_id];
    }
    return text != NULL ? text : "";
}
