TEMPLATE = subdirs
SUBDIRS += src
!android:!ios {
  SUBDIRS += test
  # The test links against the library built by src.
  test.depends += src
}
