#ifdef __ANDROID__
#include <jni.h>
#include <SDL3/SDL_system.h>
#include <stdlib.h>
#include <string.h>
#include "pacman.h"
#include "sdlgui_i18n.h"

static pacman_t android_backend;

static int android_error(JNIEnv *env){
    if(!(*env)->ExceptionCheck(env)){
        return 0;
    }
    (*env)->ExceptionDescribe(env);
    (*env)->ExceptionClear(env);
    return 1;
}

static void android_add(const char *name,const char *version,const char *id,int installed){
    package_t pkg={
        .from=&android_backend,.name=strdup(name),.version=strdup(version),
        .meta_data=strdup(id),.owns_meta_data=1,.description=strdup(id),
        .stat=installed?PKG_STAT_INSTALLED:PKG_STAT_NULL,.size=(unsigned long)-1
    };
    if(installed){
        pkg_add(&pkg);
    }else{
        pkg_available_add(&pkg);
    }
}

/* 使用标准 UTF-8 字节而非 JNI Modified UTF-8，保留应用名中的补充字符。 */
static void android_list(void){
    JNIEnv *env=SDL_GetAndroidJNIEnv();
    if(!env||(*env)->PushLocalFrame(env,8)<0){
        return;
    }
    jobject activity=SDL_GetAndroidActivity();
    jclass cls=activity?(*env)->GetObjectClass(env,activity):NULL;
    jmethodID get=cls?(*env)->GetMethodID(env,cls,"packages","()[B"):NULL;
    jbyteArray bytes=get?(*env)->CallObjectMethod(env,activity,get):NULL;
    if(!android_error(env)&&bytes){
        jsize size=(*env)->GetArrayLength(env,bytes);
        char *rows=malloc((size_t)size+1);
        if(rows){
            (*env)->GetByteArrayRegion(env,bytes,0,size,(jbyte *)rows);
            rows[size]=0;
            char *save=NULL;
            for(char *id=strtok_r(rows,"\n",&save);id;id=strtok_r(NULL,"\n",&save)){
                char *name=strchr(id,'\t');
                char *version=name?strchr(name+1,'\t'):NULL;
                if(version){
                    *name++=0;
                    *version++=0;
                    android_add(name,version,id,1);
                }
            }
            free(rows);
        }
    }
    (*env)->PopLocalFrame(env,NULL);
}

static void android_search(const char *keyword){
    android_add(keyword,_("Search in app store"),keyword,0);
}

static int android_manage(package_t *pkg,int action){
    JNIEnv *env=SDL_GetAndroidJNIEnv();
    if(!pkg->meta_data||!env||(*env)->PushLocalFrame(env,8)<0){
        return 0;
    }
    jobject activity=SDL_GetAndroidActivity();
    jclass cls=activity?(*env)->GetObjectClass(env,activity):NULL;
    jmethodID manage=cls?(*env)->GetMethodID(env,cls,"manage","([BI)Z"):NULL;
    int ok=0;
    if(manage){
        jsize n=(jsize)strlen(pkg->meta_data);
        jbyteArray bytes=(*env)->NewByteArray(env,n);
        if(bytes){
            (*env)->SetByteArrayRegion(env,bytes,0,n,(const jbyte *)pkg->meta_data);
            ok=(*env)->CallBooleanMethod(env,activity,manage,bytes,action);
        }
    }
    int failed=android_error(env);
    (*env)->PopLocalFrame(env,NULL);
    return ok&&!failed?PACMAN_DEFERRED:0;
}

static int android_install(package_t *pkg){
    return android_manage(pkg,0);
}

static int android_update(package_t *pkg){
    return android_manage(pkg,1);
}

static int android_remove(package_t *pkg){
    return android_manage(pkg,2);
}

static pacman_t android_backend={
    .name="Android",.official=1,.update_only=1,.list_installed=android_list,
    .search=android_search,.install_package=android_install,
    .update_package=android_update,.uninstall_package=android_remove
};

pacman_t *pacman_native(void){
    return &android_backend;
}
#endif
