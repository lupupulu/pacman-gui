/* wcwidth 的简易实现：0 宽、控制字符 -1、CJK/全角/emoji 2 宽，其余 1 宽。 */
#include "win_compat.h"

int pacman_wcwidth(wchar_t wc){
    unsigned int c=(unsigned int)wc;
    if(c==0){
        return 0;
    }
    if(c<32||(c>=0x7f&&c<0xa0)){
        return -1;
    }
    if(c<0x1100){
        return 1;
    }
    if((c>=0x1100&&c<=0x115f)||
       (c>=0x2e80&&c<=0xa4cf)||
       (c>=0xac00&&c<=0xd7a3)||
       (c>=0xf900&&c<=0xfaff)||
       (c>=0xfe30&&c<=0xfe4f)||
       (c>=0xff00&&c<=0xff60)||
       (c>=0xffe0&&c<=0xffe6)||
       (c>=0x1f300&&c<=0x1f64f)||
       (c>=0x20000&&c<=0x3fffd)){
        return 2;
    }
    return 1;
}
