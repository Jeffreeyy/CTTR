// CPU panel shared by the D3D12, Vulkan and SDL presentation paths.
namespace {
void drawHints(Canvas& c,int x,int y,int s,bool root) {
    using namespace cttr::ui;
    const auto type=hints();
    const auto dark=rgba(20,14,39,255);
    const auto ink=rgba(250,248,255,255);
    for (int i=0;i<2;++i) {
        const int left=x+i*112*s;
        int label=left+19*s;
        if (type==Device::keyboard || type==Device::mouse) {
            std::string key=type==Device::mouse?(i?"RMB":"LMB"):(i?"ESC":"ENTER");
            int width=(int(key.size())*6+6)*s;
            c.fill(left,y,width,13*s,ink);
            c.text(left+3*s,y+3*s,s,key,dark);
            label=left+width+6*s;
        } else {
            const bool ps=type==Device::playstation;
            auto color=i?rgba(255,123,128,255):ps?rgba(120,196,255,255):rgba(122,232,124,255);
            for (int row=-6;row<=6;++row) {
                int dx=int(std::sqrt(43.-row*row));
                c.fill(left+(6-dx)*s,y+(6+row)*s,(dx*2+1)*s,s,color);
            }
            if (type==Device::positions) {
                for (int j=0;j<4;++j) {
                    const int u[]={5,9,5,1},v[]={9,5,1,5};
                    c.fill(left+u[j]*s,y+v[j]*s,3*s,3*s,j==i?dark:ink);
                }
            } else {
                const bool swap=type==Device::nintendo;
                c.text(left+4*s,y+3*s,s,ps?(i?"O":"X"):((i!=swap)?"B":"A"),dark);
            }
        }
        c.text(label,y+3*s,s,i?(root?"Resume":"Back"):"Select",ink);
    }
}
}

void Menu::draw(int window_width,int window_height,const Values& values,Picture& out) {
    draw_panel(window_width,window_height,values,out);
    mouse_scale_x_=mouse_scale_y_=1;
    if (out.width<=window_width && out.height<=window_height) return;

    // At less than one pixel per font dot, fit the complete panel and
    // map clicks back into the same local coordinates used for drawing.
    const float fit=std::min(float(window_width)/out.width,float(window_height)/out.height);
    const int w=std::max(1,int(out.width*fit+.5f)),h=std::max(1,int(out.height*fit+.5f));
    mouse_scale_x_=float(out.width)/w;
    mouse_scale_y_=float(out.height)/h;
    panel_x_=std::max(0,(window_width-w)/2);
    panel_y_=std::max(0,(window_height-h)/2);
    entry_x_-=out.x;
    if (page_==Page::keys) {
        rows_y_-=out.y;
        footer_y_-=out.y;
    } else entry_y_-=out.y;
    for (int y=0;y<h;++y) for (int x=0;x<w;++x) {
        int src_x=int((x+.5f)*mouse_scale_x_),src_y=int((y+.5f)*mouse_scale_y_);
        out.rgba[y*w+x]=out.rgba[src_y*out.width+src_x];
    }
    out.rgba.resize(w*h);
    out.width=w; out.height=h; out.x=panel_x_; out.y=panel_y_;
}

void Menu::draw_panel(int window_width,int window_height,const Values& values,Picture& out) {
    using namespace cttr::ui;
    if (page_==Page::keys) {
        draw_keys(window_width,window_height,values,out);
        return;
    }
    populate(values);
    selected_=std::clamp(selected_,0,count()-1);
    constexpr int width=316,rowH=16,top=39;
    const int bottom=top+count()*rowH,height=bottom+55;
    const int s=std::clamp(std::min(window_width*94/100/width,window_height*92/100/height),1,9);
    out.width=width*s; out.height=height*s;
    out.x=std::max(0,(window_width-out.width)/2);
    out.y=std::max(0,(window_height-out.height)/2);
    out.rgba.assign(std::size_t(out.width)*out.height,0);
    Canvas c{out};
    auto box=[&](int x,int y,int w,int h,unsigned color){ c.fill(x*s,y*s,w*s,h*s,color); };
    auto text=[&](int x,int y,const std::string& t,unsigned color){ c.text(x*s,y*s,s,t,color); };
    const auto dark=rgba(19,12,38,255),gold=rgba(255,216,54,255),orange=rgba(255,135,28,255);
    const auto white=rgba(255,254,248,255),muted=contrast?white:rgba(193,190,224,255);
    const auto bg=contrast?rgba(0,0,0,255):rgba(27,21,55,247);
    box(4,4,width-4,height-4,rgba(0,0,0,160));
    box(0,0,width-4,height-4,dark);
    box(2,2,width-8,height-8,orange);
    box(4,4,width-12,height-12,bg);
    box(4,4,width-12,28,dark);
    for (int i=0;i<28;++i) box(4,4+i,143-i/2,1,i<24?gold:orange);
    for (int j=0;j<4;++j)
        for (int i=0;i<4;++i)
            if ((i+j)%2==0) box(153+i*6,6+j*6,6,6,rgba(99,80,138,255));
    c.text(15*s,11*s,2*s,title_,dark);
    text(width-20-int(subtitle_.size())*6,15,subtitle_,white);
    entry_x_=out.x+10*s; entry_y_=out.y+top*s; entry_w_=(width-24)*s; entry_h_=rowH*s;
    for (int i=0;i<count();++i) {
        const auto& row=rows_[i];
        const int y=top+i*rowH;
        bool lit=i==selected_;
        if (lit) {
            for (int j=0;j<rowH;++j) box(10+(15-j)/3,y+j,width-29,1,j<14?gold:orange);
            text(17,y+4,">",dark);
        } else if (i%2 && !contrast) box(11,y,width-26,rowH,rgba(41,32,74,255));
        text(29,y+4,row.label,lit?dark:white);
        std::string value=row.value;
        if (value.size()>19) value=value.substr(0,16)+"...";
        if (row.adjust) value="< "+value+" >";
        text(width-23-int(value.size())*6,y+4,value,lit?dark:row.adjust?gold:muted);
    }
    box(12,bottom+3,width-28,1,orange);
    drawHints(c,20*s,(bottom+9)*s,s,page_==Page::main);
    const auto& line=rows_[selected_];
    if (line.adjust) text(240,bottom+12,"<> Adjust",gold);
    if (page_==Page::main) {
        text(15,bottom+27,"Free software, GPL-3.0-or-later, no warranty",muted);
        text(15,bottom+38,"github.com/Jeffreeyy/CTTR",muted);
    } else {
        const char* help=page_==Page::display?"Changes apply when play resumes.":
            page_==Page::pad && profile?"Controller file stays unchanged.":
            "Changes apply immediately.";
        if (geometry && (line.command==Command::vsync || line.command==Command::uncapped)) {
            if (!cttr::display::uncapped) help="Choose Uncapped to go above 60 FPS.";
            else if (cttr::display::vsync) help="VSync limits FPS to the display refresh rate.";
            else help="Extra frames depend on the scene and GPU.";
        }
        text(16,bottom+30,help,muted);
    }
}
