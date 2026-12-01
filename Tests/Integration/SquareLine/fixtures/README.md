These are small, original test projects written for the importer. They do not
contain downloaded SquareLine example projects or proprietary assets.

`v15/Dashboard.spj` exercises the 1.5 shape (`deepid`, IT=4 events, separate
metadata). `v16/Controls.spj` exercises the 1.6 shape (embedded `info`, no
`deepid`, IT=10 events). The values deliberately differ from serializer defaults
so a dropped property cannot accidentally pass a mapping test.

File tests stage the projects in a temporary directory and supply the existing
repository's tiny image fixture as `assets/mark.png`. Relative paths therefore
have real local bytes without introducing a second maintained asset collection.
