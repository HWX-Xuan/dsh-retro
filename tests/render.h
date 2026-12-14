/* Render the program's own client area for review, even on a hidden desktop. */
static void render_client(HWND h,int page) {
    SetWindowPos(h,NULL,-10000,-10000,0,0,SWP_NOZORDER|SWP_NOSIZE|SWP_NOACTIVATE|SWP_SHOWWINDOW);
    UpdateWindow(h);
    RECT r;GetClientRect(h,&r);
    int width=r.right,height=r.bottom;
    BITMAPINFO bi={0};
    BITMAPINFOHEADER *b=&bi.bmiHeader;
    b->biSize=sizeof *b;b->biWidth=width;b->biHeight=height;
    b->biPlanes=1;b->biBitCount=24;b->biCompression=BI_RGB;
    b->biSizeImage=((width*3+3)&~3)*height;
    HDC dc=CreateCompatibleDC(NULL);
    void *pixels;
    HBITMAP bmp=CreateDIBSection(dc,&bi,DIB_RGB_COLORS,&pixels,NULL,0);
    HGDIOBJ old=SelectObject(dc,bmp);
    SendMessageW(h,WM_PRINTCLIENT,(WPARAM)dc,PRF_CLIENT);
    for(int i=MODE;i<LAST;i++) {
        if(!ui[i]||!IsWindowVisible(ui[i]))continue;
        HWND child=ui[i];
        GetWindowRect(child,&r);
        MapWindowPoints(NULL,h,(LPPOINT)&r,2);
        int save=SaveDC(dc);
        SetViewportOrgEx(dc,r.left,r.top,NULL);
        IntersectClipRect(dc,0,0,r.right-r.left,r.bottom-r.top);
        SendMessageW(child,WM_PRINT,(WPARAM)dc,PRF_CLIENT|PRF_ERASEBKGND|PRF_NONCLIENT|PRF_CHILDREN);
        RestoreDC(dc,save);
    }
    GdiFlush();
    HANDLE f=CreateFileW(page?L"reply.bmp":L"window.bmp",GENERIC_WRITE,0,NULL,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,NULL);
    BITMAPFILEHEADER fh={0};DWORD n;
    fh.bfType=0x4d42;fh.bfOffBits=sizeof fh+sizeof *b;fh.bfSize=fh.bfOffBits+b->biSizeImage;
    WriteFile(f,&fh,sizeof fh,&n,NULL);WriteFile(f,b,sizeof *b,&n,NULL);
    WriteFile(f,pixels,b->biSizeImage,&n,NULL);CloseHandle(f);
    SelectObject(dc,old);DeleteObject(bmp);DeleteDC(dc);
    ShowWindow(h,SW_HIDE);
}
