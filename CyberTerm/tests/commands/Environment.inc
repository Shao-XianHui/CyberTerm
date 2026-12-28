// Only the desktop fixture supplies this module. No dynamic registration.
{"env","",":env temp|humidity",BothEntries,
 [](const Request &req,const Context &)->Result{
   if(!strcmp(req.args,"temp"))return {Status::Ok,nullptr,0,24,"C"};
   if(!strcmp(req.args,"humidity"))return {Status::Ok,nullptr,0,56,"%RH"};
   if(!strcmp(req.args,"unplugged"))return {Status::Failed,"Sensor unavailable"};
   if(!strcmp(req.args,"timeout"))return {Status::Timeout,"Sensor timeout"};
   return {Status::Invalid,"Usage: :env temp|humidity"};
 }},
