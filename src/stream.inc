using store::MailView;
static void mapped_reply(httplib::Response& response,std::shared_ptr<MailView> owner,
                         std::string_view data,const std::string& mime){
    if(data.empty()){response.set_content("",mime);return;}
    response.set_content_provider(data.size(),mime,[owner,data](size_t off,size_t len,httplib::DataSink& sink){
        return sink.write(data.data()+off,std::min<size_t>(len,262144));
    });
}
