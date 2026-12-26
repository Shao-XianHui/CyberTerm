#pragma once
#include <stdint.h>

namespace CT::I18n {
// Persisted in NVS and authenticated backup headers. Never renumber.
enum class Language : uint8_t { English=0, SimplifiedChinese=1 };
enum class TextId : uint16_t {
#define CT_STRING(id,en,zh) id,
#include "Messages.h"
#undef CT_STRING
  Count
};
const char *tr(TextId id);
Language language();
Language saved();
void init();
bool parse(const char *locale,Language &out);
const char *locale(Language lang);
bool setLanguage(Language lang,bool persist=true);
}

#define CT_TEXT(id) (::CT::I18n::tr(::CT::I18n::TextId::id))
