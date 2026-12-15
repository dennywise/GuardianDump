# zend-opdump

The property we exploit
-----------------------

Here’s some good news I would like to share about SourceGuardian. When its loader decodes a file, it hands the engine a real `zend_op_array` and **registers the functions and classes into the normal engine tables**, `CG(function_table)` and `CG(class_table)`. It has to, the engine can’t call a function that isn’t in standard shape in those tables. So the decoded form of every protected function is just sitting there in memory, in a structure the engine itself knows how to print.

That last part is the key. The engine ships a routine, `zend_dump_op_array()`, the same one VLD and opcache use internally, that takes an op_array and prints a clean opcode listing, operands, string literals, CV (variable) names and all. If I can call that routine on every entry in those two tables, I’ve dumped the whole decoded program.

The extension
-------------

So I wrote a tiny Zend extension, compiled against the **exact same PHP 8.3 build** as the target (a version or build mismatch and it won’t even load, this bites everyone once). It walks both tables and dumps every user function and method. The core is about this short:

```c
/* opdump.c  —  build: phpize && ./configure && make, against the SAME php build */
#include "php.h"
#include "zend_compile.h"
#include "zend_dump.h"      /* zend_dump_op_array() */

static void opdump_all(void) {
    zend_function *fn;
    zend_class_entry *ce;

    /* 1. top-level user functions the loader decoded */
    ZEND_HASH_FOREACH_PTR(CG(function_table), fn) {
        if (fn->type == ZEND_USER_FUNCTION)
            zend_dump_op_array(&fn->op_array, 0, "opdump", NULL);
    } ZEND_HASH_FOREACH_END();

    /* 2. methods on every user class */
    ZEND_HASH_FOREACH_PTR(CG(class_table), ce) {
        if (ce->type != ZEND_USER_CLASS) continue;
        ZEND_HASH_FOREACH_PTR(&ce->function_table, fn) {
            if (fn->type == ZEND_USER_FUNCTION)
                zend_dump_op_array(&fn->op_array, 0, "opdump", NULL);
        } ZEND_HASH_FOREACH_END();
    } ZEND_HASH_FOREACH_END();
}

/* expose opdump() to PHP so we can trigger it from script land */
PHP_FUNCTION(opdump) { opdump_all(); }
```

PS: `zend_dump_op_array()`’s exact signature has shifted a little between PHP versions, so check `zend_dump.h` in your build and match it. The idea doesn’t change, iterate the tables, call the dumper.

The timing trick
----------------

Now the catch that actually cost me time. If you call `opdump()` at the top of a script, the tables are nearly empty, the loader hasn’t decoded anything yet. And if you call it at the bottom, you often never get there, because SourceGuardian’s guard likes to `die()` early. It runs its license and environment checks and bails out before your code ever executes.

The fix is to not run inline at all. Arm the dumper from a shutdown hook:

```php
register_shutdown_function('opdump');
```

PHP runs shutdown functions even after a `die()`. So by the time the engine is tearing down, the loader has long since decoded the protected units and populated the tables, and `opdump()` walks them and prints everything it decoded. Guard bails out? Doesn’t matter, the shutdown hook still fires, and the tables are already full.

If you can’t get your own line into the target, the same hook works from an `auto_prepend_file`:

```
php -d zend_extension=./modules/opdump.so \
    -d auto_prepend_file=prepend.php \
    protected.php
```
where `prepend.php` is just `<?php register_shutdown_function('opdump');`.

What you get
------------

Out comes a clean opcode listing for every function and method the loader decoded. The method names are there, so the class structure is obvious. The string literals are all there, so hardcoded paths, SQL and command templates read straight off the page. It is not the developer’s source, there are no comments and the control flow is opcodes, not `if`/`for`, but for finding a vulnerability it is everything you need.

A worked example, a method with a traversal
--------------------------------------------

Enough theory, here’s one. Say the dump gives back this method (a small stand-in, but the listing is the exact shape you get from a decoded unit, because `zend_dump_op_array` prints them all the same):

```
ReportManager::readReport:
     ; (lines=12, args=1, vars=2, tmps=4)
0000 CV0($id) = RECV 1
0001 T2 = CONCAT string("/var/reports/") CV0($id)
0002 T3 = CONCAT T2 string(".log")
0003 ASSIGN CV1($path) T3
0004 INIT_FCALL 1 96 string("file_get_contents")
0005 SEND_VAR CV1($path) 1
0006 DO_ICALL
0007 RETURN
```

I read every dump the same way. Grep the `INIT_FCALL` lines first, they name every call the code makes. Line `0004` is `file_get_contents`, a file-read sink. Now walk backwards: line `0005` sends `CV1($path)` into it, line `0003` built `$path` from a `CONCAT` chain, and line `0001` drops `CV0($id)` straight between `"/var/reports/"` and `".log"`. And `CV0($id)` is the method’s first parameter, `RECV 1` on line `0000`.

No bounds, no `basename()`, no realpath check anywhere in between. If `$id` reaches this method from a request, `../../../../etc/passwd` style input climbs straight out of `/var/reports/` and reads any file the process can. That’s a path traversal, pulled out of eight opcodes without ever seeing the method’s source. The string literals even handed me the prefix and suffix, so I know exactly what my payload has to climb out of.

