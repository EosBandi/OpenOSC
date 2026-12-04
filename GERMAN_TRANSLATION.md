# German translation status

The German (`de`) locale now contains translations for all 1,491 message identifiers defined by `locales/en.json`. It is marked complete, so no English fallback is expected for ordinary UI strings.

- German is listed immediately after English in the language picker.
- Dynamic placeholders and the source locale metadata are preserved.
- The font build must be regenerated so the localized faces and language pack include German umlauts and ß.
- On-device review is still recommended for terminology, abbreviations, and line lengths on both supported instrument models.

For local builds after changing translations:

```sh
python -m pip install fonttools
python scripts/build_fonts.py
python scripts/i18n.py generate
python scripts/i18n.py check
python scripts/build_fonts.py --check
```
