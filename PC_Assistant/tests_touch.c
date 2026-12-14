#include <assert.h>
#include <string.h>
#include "app/espcfg.h"

int main(void)
{
        char config[65537] = "[touch]\r\nLeft=15,5 ; keep\r\nextra=yes\r\n[event]\r\nupSD=[sa:7]\r\n";
        int values[] = {9,4,16,6,100,1};
        unsigned n = espcfg_patch_touch(config,values);
        assert(n && n==strlen(config));
        assert(strstr(config,"Left=9,4 ; keep\r\nextra=yes"));
        assert(strstr(config,"middle=16,6") && strstr(config,"right=100,1"));
        assert(strstr(config,"[event]\r\nupSD=[sa:7]"));
        strcpy(config,"[system]\n");
        assert(espcfg_patch_touch(config, values));
        assert(strstr(config,"[touch]\nleft=9,4"));
        strcpy(config,"[touch]\nleft=9,4\nleft=11,4");
        assert(!espcfg_patch_touch(config,values));
        values[1]=9;
        strcpy(config,"[system]");
        assert(!espcfg_patch_touch(config,values));
        return 0;
}
