// Included inside the registry. Primary name, aliases, usage, policy, handler.
{"help","h ?",":help / :h / :?     Help",NoArgs,intent<Action::Help>},
{"q","quit q!",":q / :quit / :q!    Back / end SSH",NoArgs,intent<Action::Quit>},
{"home","",":home               Home",NoArgs|OfflineOnly,intent<Action::Home>},
{"tty","",":tty                USB terminal",NoArgs|OfflineOnly,intent<Action::Tty>},
{"accounts","ls",":accounts / :ls     SSH profiles",NoArgs|OfflineOnly,intent<Action::Accounts>},
{"info","",":info               System info",NoArgs,intent<Action::Info>},
{"key","",":key                View / deploy key",NoArgs,intent<Action::DeviceKey>},
{"sound","",":sound [on|off|toggle]",Normal,sound},
{"scroll","",":scroll             Scrollback",NoArgs,intent<Action::Scroll>},
{"bt","",":bt [reconnect|forget]",Normal,bluetooth},
{"wifi","",":wifi [scan|saved|on|off]",Normal,wifi},
{"tutor","vimtutor",":tutor / :vimtutor  Vi tutor",NoArgs|OfflineOnly,intent<Action::Tutorial>},
{"clock","sleep",":clock / :sleep     Standby",NoArgs,intent<Action::Sleep>},
{"lock","",":lock               Lock now",NoArgs,intent<Action::Lock>},
{"pin","",":pin                Configure PIN",NoArgs|OfflineOnly,intent<Action::Pin>},
{"alias","",":alias <id|alias|user@host> [new]",OfflineOnly,renameAccount},
{"ssh","connect",":ssh / :connect [-k] alias|user@host[:port]",OfflineOnly,intent<Action::Login>},
{"add","new",":add / :new [-k] [-a alias] user@host",OfflineOnly,intent<Action::EditAccount>},
{"del","rm",":del / :rm <id|alias|user@host>",OfflineOnly,deleteAccount},
#ifdef CT_TEST_ENV
#include "Environment.inc"
#endif
