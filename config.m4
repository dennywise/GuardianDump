PHP_ARG_ENABLE([jbdump],[enable jbdump],[--enable-jbdump],[yes])
if test "$PHP_JBDUMP" != "no"; then
  PHP_NEW_EXTENSION(jbdump, jbdump.c, $ext_shared)
fi
