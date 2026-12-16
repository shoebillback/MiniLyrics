// MiniLyrics. GPL-3.0-or-later.
#pragma once
template<class T> class Com {
 T* p=nullptr;
 public:Com()=default;~Com(){reset();}Com(const Com&)=delete;Com&operator=(const Com&)=delete;
 Com(Com&&o)noexcept:p(o.p){o.p=nullptr;}Com&operator=(Com&&o)noexcept{if(this!=&o){reset();p=o.p;o.p=nullptr;}return *this;}
 T* get()const{return p;}T*operator->()const{return p;}explicit operator bool()const{return p!=nullptr;}
 T**put(){reset();return &p;}void reset(){if(p){p->Release();p=nullptr;}}
};
