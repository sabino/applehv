/* SPDX-License-Identifier: MIT. Host preview adapter, no hardware I/O. */
#include "menu.h"
static uint32_t frame[AHV_MENU_WIDTH*AHV_MENU_HEIGHT];
static AhvMenu menu;
static AhvMenuEntry entries[] = {
    {313,"iPhone OS 3.1.3","Port not installed",{3,1,3},10,0,0},
    {114,"iPhone OS 1.1.4","iPhone - M68AP",{1,1,4},10,1,0},
    {115,"iPhone OS 1.1.4","iPod - N45AP",{1,1,4},0,1,0},
    {1,"Jumpdrive","Recovery",{0,0,0},0,1,1}
};
void preview_reset(uint32_t now)
{
    (void)ahv_menu_init(&menu,entries,4,now);
}
uint32_t preview_update(uint32_t event, uint32_t now)
{
    return ahv_menu_update(&menu,(AhvMenuEvent)event,now);
}
uint32_t *preview_frame(void)
{
    (void)ahv_menu_render(&menu,frame,sizeof(frame)/sizeof(frame[0]),AHV_MENU_WIDTH);
    return frame;
}
uint32_t preview_selected(void) { return (uint32_t)menu.selected; }
uint32_t preview_seconds(void) { return ahv_menu_seconds(&menu); }
