#include "configui/radio-ui.c"
void capture_remote_detail(bool active){detail_page=active?REMOTE_DETAIL:LIST;dirty=true;refresh(NULL);}
void password(void){chosen=view.list[0];editing=dirty=true;refresh(NULL);}
