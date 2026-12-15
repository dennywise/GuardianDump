#include "php.h"
#include "Zend/Optimizer/zend_dump.h"

static void (*orig_execute_ex)(zend_execute_data *);
static void *seen[8192]; static int nseen=0;
static int already(void*p){for(int i=0;i<nseen;i++)if(seen[i]==p)return 1; if(nseen<8192)seen[nseen++]=p; return 0;}

static void my_execute_ex(zend_execute_data *ex){
    zend_function *f = ex->func;
    if (f && f->type==ZEND_USER_FUNCTION && f->op_array.function_name==NULL) {
        if(!already(&f->op_array)){
            const char *fn = f->op_array.filename ? ZSTR_VAL(f->op_array.filename) : "?";
            fprintf(stderr,"\n@@@TOPLEVEL %s@@@\n", fn);
            zend_dump_op_array(&f->op_array,0,"TOPLEVEL",NULL);
        }
    }
    orig_execute_ex(ex);
}

static void jb_walk(HashTable *ht,const char*kind,const char*cls){
    zend_string*key; zend_function*fn;
    ZEND_HASH_FOREACH_STR_KEY_PTR(ht,key,fn){
        if(!key||!fn||fn->type!=ZEND_USER_FUNCTION)continue;
        char msg[600];
        if(cls)snprintf(msg,sizeof msg,"%s %s::%s",kind,cls,ZSTR_VAL(key));
        else snprintf(msg,sizeof msg,"%s %s",kind,ZSTR_VAL(key));
        fprintf(stderr,"\n@@@FN %s@@@\n",msg);
        zend_dump_op_array(&fn->op_array,0,msg,NULL);
    } ZEND_HASH_FOREACH_END();
}

PHP_FUNCTION(jbdump){
    (void)execute_data;(void)return_value;
    fprintf(stderr,"\n@@@JBDUMP_BEGIN@@@\n");
    jb_walk(CG(function_table),"FUNCTION",NULL);
    zend_string*ckey; zend_class_entry*ce;
    ZEND_HASH_FOREACH_STR_KEY_PTR(CG(class_table),ckey,ce){
        if(!ckey||!ce||ce->type!=ZEND_USER_CLASS)continue;
        jb_walk(&ce->function_table,"METHOD",ZSTR_VAL(ce->name));
    } ZEND_HASH_FOREACH_END();
    fprintf(stderr,"\n@@@JBDUMP_END@@@\n");
}

static PHP_MINIT_FUNCTION(jbdump){ orig_execute_ex=zend_execute_ex; zend_execute_ex=my_execute_ex; return SUCCESS; }
static PHP_MSHUTDOWN_FUNCTION(jbdump){ zend_execute_ex=orig_execute_ex; return SUCCESS; }

static const zend_function_entry jbdump_functions[] = { PHP_FE(jbdump,NULL) PHP_FE_END };
zend_module_entry jbdump_module_entry = {
    STANDARD_MODULE_HEADER,"jbdump",jbdump_functions,
    PHP_MINIT(jbdump),PHP_MSHUTDOWN(jbdump),NULL,NULL,NULL,
    "0.2",STANDARD_MODULE_PROPERTIES
};
ZEND_GET_MODULE(jbdump)
