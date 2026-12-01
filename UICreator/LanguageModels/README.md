# Language-model editor integration

The LVGL generator window and playground stay here. The trainer, CLI, codec,
wordlists and statistical tests are maintained only in AdvancedKeyboard's
`tools/NativeTrieGenerator` and `tools/ModelCodec`. This CMake bridge compiles
those sources. See [the shared tool guide](../../3rdParty/AdvancedKeyboard/tools/README.md).

The **Remove offensive words** checkbox starts checked and is saved with the
other generator settings. It uses only the selected language's list, excluding
matches from every n-gram order before counting. Clearing it keeps the original
corpus vocabulary. Existing settings files without this option use the checked
default. A missing list is reported as an error when filtering is enabled.

Build assets include the prepared AdvancedKeyboard `datasets/offensive` directory
under the application's `language-models/offensive` folder, retaining the list
metadata and source notices. The lists are curated starter data; context,
regional usage and ambiguous meanings still need review.
