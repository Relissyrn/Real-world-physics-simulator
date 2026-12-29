// =============================================================================
//  circuit_tests_software.hpp  -  checks of what runs on the simulated computers:
//                                 machine code, files, libraries, and programs
//                                 that run outside the lab
// =============================================================================
//  A part of circuit_tests.cpp, whose helpers it uses. The machine code was made by
//  avr-gcc 7.3.0 from the sources in reference/chip/. What it has to give is worked
//  out here by the formulas of Microchip's "AVR Instruction Set Manual" and of the
//  data sheet of the ATmega328P. What the Python programs have to print was made by
//  CPython 3.11, but for gpiozero's: that was worked out by its documentation.
// =============================================================================
#pragma once

#include "circuit/avr.hpp"
#include "circuit/outside.hpp"

#include <deque>

namespace {

// ---- Machine code -------------------------------------------------------------------------------------------------------------------
const char* const kAluCode = R"_(:100000002224C0E0D1E0EFE7F0E06DD0CC24DD2485
:10001000EE244C2D5D2D00241124EFBE0995FFB672
:10002000880C991C821C8426A80CB91C880C991C6D
:10003000821C8F24A80CB91C880C991C821C80245B
:10004000A80CB91C880C991C821C8124A80CB91C12
:10005000E394E2FEDECFD394D9F6C394C1F649D03F
:10006000EF3999F640D0CC24EE244C2DEFBE099503
:10007000FFB6880C991C821C8426A80CB91C880C1D
:10008000991C821C8F24A80CB91CE394E6FEEDCFCA
:10009000C39451F72ED0E73D29F725D0CC24DD2499
:1000A000C6010D2D0F730FBF0995FFB6880C991C63
:1000B000821C8826A80CB91C880C991C821C8926D5
:1000C000A80CB91C880C991C821C8F24A80CB91C84
:1000D000C39431F7D39421F70CD0E73EF1F60AE54B
:1000E0000093F008FFCF01E0802E9924AA24BB24BE
:1000F000089589929992A992B99232960895450FDE
:100100000895451F0895451B0895450B089545170B
:1001100008954507089545230895452B08954527DB
:100120000895459F089545020895450308954D0398
:100130000895C5030895CD030895452F089540956A
:1001400008954195089542950895439508954A95D7
:10015000089545950895469508954795089540500A
:100160000895415008954F570895405808954F5F9E
:10017000089540400895414008954F4708954048EC
:1001800008954F4F08954030089540310895403804
:1001900008954F3F089540700895417808954F7F26
:1001A0000895406008954861089540680895009654
:1001B00008950196089581960895CF960895009721
:0E01C00008950197089581970895CF970895A7
:00000001FF
)_";
const char* const kTimesCode = R"_(:1000000026C03CC355AAA0E8B1E020EA2D93239571
:10001000203BE1F7A8E8ED01FD0122E134E38FEF99
:1000200090E100240EBA0FBE08953FB68DB63D0193
:10003000D201641B64506D932D933D938D939D93DA
:100040006D92CD93ED933D928D922D01089500E038
:10005000402E02E0502E01E000938100D4DF409159
:100060008400509185006091840070918500DDDFEF
:10007000CADF4091840050918500000060918400A7
:1000800070918500D2DFBFDF4091840050918500E0
:100090009C016091840070918500C7DFB4DF4091BE
:1000A0008400509185002C916091840070918500AE
:1000B000BCDFA9DF40918400509185002D916091B3
:1000C000840070918500B1DF9EDF409184005091E3
:1000D00085002E916091840070918500A6DF93DFEA
:1000E0004091840050918500299160918400709125
:1000F00085009BDF88DF40918400509185002A9124
:10010000609184007091850090DF7DDF40918400D4
:10011000509185002D81609184007091850085DF6C
:1001200072DF40918400509185002191609184009C
:10013000709185007ADF67DF4091840050918500DF
:10014000229160918400709185006FDF5CDF4091A7
:100150008400509185002781609184007091850012
:1001600064DF51DF4091840050918500209183012C
:10017000609184007091850058DF45DF40918400D4
:10018000509185003D932E9160918400709185007F
:100190004CDF39DF40918400509185003E932C91D3
:1001A000609184007091850040DF2DDF40918400D4
:1001B0005091850039932081609184007091850071
:1001C00034DF21DF40918400509185003A932291E1
:1001D000609184007091850028DF15DF40918400D4
:1001E000509185003B83238160918400709185004C
:1001F0001CDF09DF409184005091850031932C91E0
:10020000609184007091850010DFFDDE40918400D4
:100210005091850032932E916091840070918500F9
:1002200004DFF1DE409184005091850034832C81FD
:100230006091840070918500F8DEE5DE40918400D5
:1002400050918500309388012C91609184007091C9
:100250008500EBDED8DE40918400509185003F930D
:100260002F916091840070918500DFDECCDE40919B
:10027000840050918500E2E0F0E025913491609196
:10028000840070918500D1DEBEDE409184005091E3
:100290008500E2E0F0E0C895202D60918400709127
:1002A0008500C3DEB0DE409184005091850001C01E
:1002B00020E06091840070918500B7DEA4DE40915B
:1002C0008400509185000C94660120E060918400C8
:1002D00070918500AADE97DE4091840050918500E0
:1002E00001D002C027E008956091840070918500DC
:1002F0009CDE89DE40918400509185000E9481013E
:1003000002C027E0089560918400709185008DDE21
:100310007ADE4091840050918500E1E9F1E0099492
:1003200020E060918400709185007FDE6CDE40915A
:10033000840050918500EFE9F1E0099502C027E0C3
:10034000089560918400709185006FDE5CDE4091BD
:1003500084005091850001D001C01895F8946091F7
:1003600084007091850061DE4EDE409184005091E2
:100370008500089408F020E0609184007091850069
:1003800054DE41DE4091840050918500889408F04D
:1003900020E0609184007091850047DE34DE40915A
:1003A000840050918500189411F409F020E06091C8
:1003B00084007091850039DE26DE409184005091E2
:1003C000850020FD20E060918400709185002DDE85
:1003D0001ADE409184005091850021FD20E060915B
:1003E00084007091850021DE0EDE409184005091E2
:1003F000850020FF2091810160918400709185002B
:1004000014DE01DE409184005091850020FD209192
:100410008101609184007091850007DEF4DD4091D8
:10042000840050918500231320E060918400709136
:100430008500FBDDE8DD40918400509185002213AA
:1004400020E06091840070918500EFDDDCDD40915B
:1004500084005091850022133093880160918400BC
:1004600070918500E2DDCFDD4091840050918500E0
:10047000F39AF69A2EB3F3983EB36091840070918C
:100480008500D3DDC0DD4091840050918500F39953
:1004900020E06091840070918500C7DDB4DD40915B
:1004A000840050918500F39B20E06091840070915E
:1004B0008500BBDDA8DD4091840050918500F39953
:1004C000209181016091840070918500AEDD9BDDFB
:1004D00040918400509185003EBB2EB36091840012
:1004E00070918500A2DD8FDD4091840050918500E0
:1004F00021FB30F9609184007091850096DD83DDE9
:10050000409184005091850019963997609184003C
:10051000709185008ADD77DD4091840050918500DF
:10052000239F900160918400709185007EDD6BDDDA
:100530004091840050918500089418942894389430
:100540004894589468942FB788949894A894B89431
:10055000C894D894E8943FB7609184007091850066
:1005600064DD51DD4091840050918500A895609133
:1005700084007091850059DD0AE50093F008FFCFF3
:00000001FF
)_";
const char* const kPortsCode = R"_(:100000000C9434000C9421010C9434000C943400B2
:100010000C9434000C9432010C9434000C94340091
:100020000C9434000C9434000C94DE000C943400D6
:100030000C9434000C9434000C94BF000C943400E5
:100040000C9434000C9434000C9443010C94600123
:100050000C9434000C940B010C9434000C94340078
:100060000C9434000C94340011241FBECFEFD8E060
:10007000DEBFCDBF11E0A0E0B1E0E2E7F7E002C0F3
:1000800005900D92AC37B107D9F721E0ACE7B1E0AC
:1000900001C01D92A63DB207E1F70E948B01FFCF80
:1000A0009091890120918801921B9F33C8F7E091BC
:1000B0008901EF73F0E0E657FE4F8083809189015C
:1000C0008F5F809389018091C10080628093C1001D
:1000D0000895CF92DF92EF92FF920F931F93CF93E9
:1000E000DF936B01EC018991882319F00E94500085
:1000F000FACF80E20E94500005E010E0C0E1D7E2B4
:100100008AE0E82EF12CCC16DD0618F4C130D105BA
:1001100059F4C601BE010E94A503CB01B7010E949C
:10012000A503805D0E945000CE01B7010E94A50387
:10013000EB010150110939F78AE0DF91CF911F914E
:100140000F91FF90EF90DF90CF900C945000846857
:100150008093BC008091BC0087FFFCCF8091B900E8
:10016000887F08958093BB0080E00C94A70084E909
:100170008093BC008091BC0084FDFCCF08951F9249
:100180000F920FB60F9211248F939F938091D401F9
:100190009091D50101969093D5018093D4018091DF
:1001A0008400909185009093D3018093D2019F9118
:1001B0008F910F900FBE0F901F9018951F920F9266
:1001C0000FB60F9211248F939F93EF93FF9380911B
:1001D0007C01833088F4E0917C0181E08E0F809374
:1001E0007C01F0E08091860090918700EE0FFF1F68
:1001F000E453FE4F918380838091810090E48927AE
:1002000080938100FF91EF919F918F910F900FBE8E
:100210000F901F9018951F920F920FB60F921124F6
:100220008F939F9380917800909179009093CB0168
:100230008093CA019F918F910F900FBE0F901F90D6
:1002400018951F920F920FB60F9211248F938091E1
:100250007E018F5F80937E018F910F900FBE0F9074
:100260001F9018951F920F920FB60F9211248F9323
:1002700080917D018F5F80937D018F910F900FBEE4
:100280000F901F9018951F920F920FB60F92112486
:100290008F93EF93FF93E0917F0181E08E0F809326
:1002A0007F01E770F0E08091C600E058FE4F808348
:1002B000FF91EF918F910F900FBE0F901F901895A7
:1002C0001F920F920FB60F9211248F939F93EF936B
:1002D000FF93909189018091880198130EC08091BD
:1002E000C1008F7D8093C100FF91EF919F918F910D
:1002F0000F900FBE0F901F901895E091880181E03C
:100300008E0F80938801EF73F0E0E657FE4F8081F7
:100310008093C600E9CFCF93DF931F92CDB7DEB7AE
:1003200080E190E09093C5008093C40082E08093C8
:10033000C00096E09093C20098E99093C10084BDFC
:1003400093E095BD99EF97BD80936E0081E0809317
:1003500081007894F999FECF85E090E092BD81BD4F
:10036000F89A80B58F3F09F447C0F999FECF85E030
:1003700090E092BD81BDF89A60B570E080E091E0B8
:100380000E946900E0917F0180917F018E17E1F367
:10039000E770F0E0E058FE4F608170E086E091E0A9
:1003A0000E9469005D9A8091C10085FDFCCF80E2CA
:1003B00080936D0084E08BBB809368000091D40132
:1003C0001091D50185E083BF889513BE60917D01B2
:1003D00070E08CE091E00E9469006091D40170911E
:1003E000D501601B710B82E191E00E94690081E000
:1003F00083BF889513BEFCCF8091D4019091D50125
:100400002091D4013091D50128173907C9F3809183
:10041000D2019091D3012091D4013091D501409126
:10042000D4015091D50142175307C9F36091D2010D
:100430007091D301681B790B85E191E00E946900FE
:100440008AB188618AB98FE38093B40083E2809394
:10045000B00082E08093B10080918100806480933D
:10046000810080E286BB80936F0080917C018330A5
:10047000E0F310926F001092B0006091CE01709185
:10048000CF018091CC019091CD01681B790B8AE15D
:1004900091E00E9469006091D0017091D10180913A
:1004A000CC019091CD01681B790B8FE191E00E9406
:1004B000690080E480937C008FEC80937A0080ED6B
:1004C00097E09093CB018093CA018091CA019091EB
:1004D000CB0181159440C8F780ED97E09093CB0154
:1004E0008093CA01E0908400F090850080917A00AA
:1004F000806480937A008091CA019091CB0181152C
:100500009440C8F700918400109185006091CA0161
:100510007091CB0186E291E00E946900B801605CB5
:100520007F4F6E197F09660F672F661F770B7195D6
:100530008AE291E00E9469008EE480937C0080ED65
:1005400097E09093CB018093CA012091D401309120
:10055000D5018091D4019091D501821B930B029714
:10056000C0F380917A00806480937A008091CA0100
:100570009091CB0181159440C8F76091CA017091A8
:10058000CB0180E391E00E94690084B18C6284B960
:1005900081E58CBD809184009091850025EA2EBD77
:1005A0000DB407FEFDCF0091840010918500081B5B
:1005B000190B6EB570E088E391E00E946900B80104
:1005C00084E0769567958A95E1F78CE391E00E9447
:1005D000690088E48093B80080E20E94A700682F39
:1005E00070E088E591E00E94690080E40E94B2001A
:1005F000682F70E083E491E00E9469000E94B700D8
:1006000080E20E94A70080EA0E94B200682F70E09A
:100610008AE491E00E94690081E00E94B20083E2D6
:100620000E94B2008AE50E94B20083EC0E94B200F0
:10063000682F70E080E591E00E9469000E94B70099
:1006400080E20E94A70080EA0E94B2008831B1F7E0
:1006500081E00E94B20083E20E94B20080E20E9428
:10066000A700682F70E086E591E00E94690081EAAA
:100670000E94B20080E40E94A7006091BB0070E07D
:100680008EE591E00E94690080E00E94A7006091E1
:10069000BB0070E084E691E00E9469006091B900BF
:1006A000687F70E08BE691E00E9469000E94B700CD
:1006B00082E08093690081E08DBB8AE020E129B966
:1006C00019829981923320F499819F5F9983F9CFA0
:1006D0008150A9F760917E0170E080E791E00E946F
:1006E0006900F999FECF85E090E092BD81BD8DE46F
:1006F00080BDF894FA9AF99A78940091D4011091F7
:10070000D501F999FECFF999FECF85E090E092BD31
:1007100081BDF89A60B570E086E791E00E946900BB
:100720006091D4017091D501601B710B82E191E061
:100730000E9469008091C10085FDFCCF88E1809313
:10074000600088E080936000FFCFAA1BBB1B51E1D3
:1007500007C0AA1FBB1FA617B70710F0A61BB70B31
:10076000881F991F5A95A9F780959095BC01CD01D6
:020770000895EA
:10077200616761696E00686561726400776F6B65BD
:100782006E006D73007469636B006869676800705E
:100792006572696F6400616463007469636B7300FE
:1007A20062616E6467617000737069006379636C83
:1007B2006573006E6F626F647900746865726500BC
:1007C20074616B656E007265737461727400666940
:1007D200727374007365636F6E64006C617374008E
:0C07E20066616C6C730077726F746500C8
:00000001FF
)_";
// What a compiler wrote for the sketch of the ready circuit "sine", with its notes for debuggers.
const char* const kSineElf = R"_(
f0VMRgEBAQAAAAAAAAAAAAIAUwABAAAAAAAAADQAAABEEgAABQAAADQAIAACACgACwAIAAEAAAB0AAAAAAAAAAAAAABOAgAATgIAAAUAAAACAAAAAQAAAMICAAAAAYAAAAGAAAAAAAAIAQAABgAAAAEAAAAMlDQA
DJQ0AAyUNAAMlDQADJQ0AAyUNAAMlDQADJQ0AAyUNAAMlEUADJQ0AAyUNAAMlDQADJQ0AAyUNAAMlDQADJQ0AAyUNAAMlDQADJQ0AAyUNAAMlDQADJQ0AAyUNAAMlDQADJQ0ABEkH77P79jg3r/NvyLgoOCx4AHA
HZKoMLIH4fcOlJEA/88fkg+SD7YPkhEkT5Nfk2+Tf5OPk5+Tr5O/k++T/5NAkQABUJEBAWCRAgFwkQMBgJEEAZCRBQGgkQYBsJEHAYQPlR+mH7cfgJMEAZCTBQGgkwYBsJMHAYCRBAGQkQUBoJEGAbCRBwGLL5kn
qie7J4hfnk/8AYCBgJO0AP+R75G/ka+Rn5GPkX+Rb5FfkU+RD5APvg+QH5AYlejg8eDI4NLggSyRLFjnpS6xLMEs0Sx2AYDojg2Bk1Unt/xalUstOi0pLajktuAOlA0BZy94L4kvmSeH/ZqVxg7XHuge+R5VJ/f8
WpVPLT4tLS0OlA0BZy94L4kvmSeH/ZqVhhqXCqgKuQrOF98HofaI4Iq5g+KAk7AAgeCAk7EAgJNwAIDkgJN8AIfogJN6AHiUgJF6AIBkgJN6AICRegCG/fzPIJF4ADCReQD4lFDgQOAuXD9PT09fT2zrceOE4JDg
DpT9AGCTAAFwkwEBgJMCAZCTAwHcz9sBj5Ofkw6UDQG/ka+Rop+ADZEdo5+QDbKfkA0RJAiVDpQYAaWfkA20n5ANpJ+ADZEdESQIlaKfsAGzn8ABo59wDYEdESSRHbKfcA2BHREkkR0IlSoBAAACAAAAAAAEASUA
AAAEAAAAAAMBAAAAAAAAAAAAAAAAAAAAAAAAAgEGGQAAAAIBCBcAAAADAgVpbnQAAgIH3QAAAAIEBe8AAAACBAfYAAAABEwAAAACCAXqAAAAAggH0wAAAAUwAAAAdgAAAAY+AAAA/wAHEgAAAAEFZgAAAAEFAwgB
gAAHyAAAAAEGUwAAAAEFAwQBgAAHDQAAAAEGUwAAAAEFAwABgAAIAc4AAAABDTcAAAAiAQAA+gEAAAOSIAIBGAEAAAl4AAEORQAAAAAAAAAJeQABDkUAAAAqAAAACjoBAACSAQAA/gAAAAlpAAEPNwAAAFYAAAAA
C7QBAAD6AQAADMIAAAABHkwAAACjAAAAAAANAfgAAAABCIoAAAAiAQAAwAAAAAEAtwAAAAIAuAAAAAQB0gAAAPoBAAAaAgAALi4vLi4vLi4vLi4vZ2NjL2xpYmdjYy9jb25maWcvYXZyL2xpYjFmdW5jcy5TAC9o
b21lL2plbmtpbnMtbWluZ3czMi93b3Jrc3BhY2UvYXZyLWdjYy1zdGFnaW5nL2xhYmVsL1VidW50dTE0LjA0eDY0LW1pbmd3MzIvZ2NjLWJ1aWxkL2F2ci9hdnI1L2xpYmdjYwBHTlUgQVMgMi4yNgABgLcAAAAC
AMwAAAAEAYIBAAB0AAAAhAAAAC4uLy4uLy4uLy4uL2djYy9saWJnY2MvY29uZmlnL2F2ci9saWIxZnVuY3MuUwAvaG9tZS9qZW5raW5zLW1pbmd3MzIvd29ya3NwYWNlL2F2ci1nY2Mtc3RhZ2luZy9sYWJlbC9V
YnVudHUxNC4wNHg2NC1taW5ndzMyL2djYy1idWlsZC9hdnIvYXZyNS9saWJnY2MAR05VIEFTIDIuMjYAAYC3AAAAAgDgAAAABAEIAgAAGgIAADACAAAuLi8uLi8uLi8uLi9nY2MvbGliZ2NjL2NvbmZpZy9hdnIv
bGliMWZ1bmNzLlMAL2hvbWUvamVua2lucy1taW5ndzMyL3dvcmtzcGFjZS9hdnItZ2NjLXN0YWdpbmcvbGFiZWwvVWJ1bnR1MTQuMDR4NjQtbWluZ3czMi9nY2MtYnVpbGQvYXZyL2F2cjUvbGliZ2NjAEdOVSBB
UyAyLjI2AAGAtwAAAAIA9AAAAAQBmgIAADACAABOAgAALi4vLi4vLi4vLi4vZ2NjL2xpYmdjYy9jb25maWcvYXZyL2xpYjFmdW5jcy5TAC9ob21lL2plbmtpbnMtbWluZ3czMi93b3Jrc3BhY2UvYXZyLWdjYy1z
dGFnaW5nL2xhYmVsL1VidW50dTE0LjA0eDY0LW1pbmd3MzIvZ2NjLWJ1aWxkL2F2ci9hdnI1L2xpYmdjYwBHTlUgQVMgMi4yNgABgAERASUOEwsDDhsOVQYRAVIBEAYAAAIkAAsLPgsDDgAAAyQACws+CwMIAAAE
NQBJEwAABQEBSRMBEwAABiEASRMvCwAABzQAAw46CzsLSRM/DAIKAAAILgE/DAMOOgs7C0kTEQESAUAKl0IMARMAAAk0AAMIOgs7C0kTAgYAAAoLAREBEgEBEwAACwsBEQESAQAADDQAAw46CzsLSRMCBgAADS4A
PwwDDjoLOwsRARIBQAaXQgwAAAABEQAQBhEBEgEDCBsIJQgTBQAAAAERABAGEQESAQMIGwglCBMFAAAAAREAEAYRARIBAwgbCCUIEwUAAAABEQAQBhEBEgEDCBsIJQgTBQAAAM4AAAACABwAAAACAfsOCgABAQEB
AAAAAQBzaW5lLmlubwAAAAAAAAUCigAAABYDAQkeAAEDAQk4AAEDAQkkAAEJHgAAAQEABQIiAQAAAwwBAwEJCAABAAIEAgMCCRAAAQACBAIDAQkGAAEAAgQCAwEJKAABAAIEAgN9CSQAAQMFCQYAAQMBCQQAAQMB
CQYAAQMBCQYAAQMBCQQAAQMBCQYAAQMBCQYAAQMCCQIAAQMBCQoAAQMBCQgAAQMBCQgAAQN/CQIAAQMCCQwAAQkeAAABAawAAAACAEEAAAACAfsOCgABAQEBAAAAAS4uLy4uLy4uLy4uL2djYy9saWJnY2MvY29u
ZmlnL2F2cgAAbGliMWZ1bmNzLlMAAQAAAAAFAvoBAAADhwUBAwEJAgABAwEJAgABAwEJAgABAwEJBAABAwEJAgABAwIJAgABAwEJAgABAwEJAgABAwEJAgABAwEJAgABAwEJAgABAwEJAgABAwEJAgABAwEJAgAB
CQIAAAEBggAAAAIAQQAAAAIB+w4KAAEBAQEAAAABLi4vLi4vLi4vLi4vZ2NjL2xpYmdjYy9jb25maWcvYXZyAABsaWIxZnVuY3MuUwABAAAAAAUCdAAAAAOIEwEDAQkCAAEDAQkCAAEDAQkCAAEDAgkCAAEDAgkC
AAEDAQkCAAEDAQkCAAEJAgAAAQGOAAAAAgBBAAAAAgH7DgoAAQEBAQAAAAEuLi8uLi8uLi8uLi9nY2MvbGliZ2NjL2NvbmZpZy9hdnIAAGxpYjFmdW5jcy5TAAEAAAAABQIaAgAAA/EEAQMBCQQAAQMBCQIAAQMB
CQIAAQMBCQIAAQMBCQIAAQMBCQIAAQMBCQIAAQMBCQIAAQMBCQIAAQkCAAABAawAAAACAEEAAAACAfsOCgABAQEBAAAAAS4uLy4uLy4uLy4uL2djYy9saWJnY2MvY29uZmlnL2F2cgAAbGliMWZ1bmNzLlMAAQAA
AAAFAjACAAADswQBAwEJAgABAwEJAgABAwEJAgABAwEJAgABAwUJAgABAwEJAgABAwEJAgABAwEJAgABAwQJAgABAwEJAgABAwEJAgABAwEJAgABAwEJAgABAwEJAgABCQIAAAEBc2luZS5pbm8uY3BwAHN0ZXAA
d2F2ZQB1bnNpZ25lZCBjaGFyAEdOVSBDKysxMSA3LjMuMCAtbW4tZmxhc2g9MSAtbW1jdT1hdnI1IC1nIC1PcyAtc3RkPWdudSsrMTEgLWZuby10aHJlYWRzYWZlLXN0YXRpY3MgLW1uLWZsYXNoPTEgLW1uby1z
a2lwLWJ1ZyAtZm5vLXJ0dGkgLWZuby1lbmZvcmNlLWVoLXNwZWNzIC1mbm8tZXhjZXB0aW9ucwBoZXJ0egBwaGFzZQBtYWluAGxvbmcgbG9uZyB1bnNpZ25lZCBpbnQAbG9uZyBsb25nIGludABfX3ZlY3Rvcl85
AEM6XFVzZXJzXGFydGd1XEFwcERhdGFcTG9jYWxcVGVtcFxjbGF1ZGVcc1w0OTE0MDY2ODQyMzBcc2NyYXRjaHBhZFx4dFxzaW5lXGIAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAABgAAAAAAAAwABAAAAAAAAAAAA
AAAAAAMAAgAAAAAAAAGAAAAAAAADAAMAAAAAAAAAAAAAAAAAAwAEAAAAAAAAAAAAAAAAAAMABQAAAAAAAAAAAAAAAAADAAYAAAAAAAAAAAAAAAAAAwAHAAEAAAAAAAAAAAAAAAQA8f8JAAAAaAAAAAAAAAAAAAIA
DwAAAAAAAAAAAAAABADx/xwAAAB+AAAAAAAAAAAAAgAwAAAAfAAAAAAAAAAAAAIAQwAAAAAAAAAAAAAABADx/1AAAAA+AAAAAAAAAAAA8f9ZAAAAPQAAAAAAAAAAAPH/YgAAAD8AAAAAAAAAAADx/2sAAAAAAAAA
AAAAAAAA8f93AAAAAQAAAAAAAAAAAPH/AAAAAAAAAAAAAAAABADx/4QAAABOAgAAAAAAAAAA8f+WAAAAMAIAAB4AAAAQAgIAogAAAKD/AAAAAAAAEADx/7kAAABoAAAAAAAAABAAAgDNAAAATgIAAAAAAAAQAAIA
1AAAAE4CAAAAAAAAEADx/+QAAABoAAAAAAAAABAAAgD2AAAAaAAAAAAAAAAQAAIAAgEAAAgCgAAAAAAAEAADAAwBAAAaAgAAFgAAABACAgAYAQAACAGAAAABAAARAAMAHQEAAAAEAAAAAAAAEADx/zQBAAAEAYAA
BAAAABEAAwA6AQAAdAAAABAAAAAQAgIASQEAAAAAAAAAAAAAEAACAFMBAAD6AQAAIAAAABACAgBcAQAAAAQAAAAAAAAQAPH/eAEAAGgAAAAAAAAAEAACAIYBAAAAAYAAAAAAABAAAwCSAQAAIgEAANgAAAASAAIA
lwEAAGAAgAAAAAAAEADx/64BAACKAAAAmAAAABIAAgC5AQAAAAQAAAAAAAAQAPH/2gEAAAABgAAEAAAAEQADAN8BAABoAAAAAAAAABAAAgDtAQAAaAAAAAAAAAAQAAIA+QEAAAABgAAAAAAAEAABAAACAAAAAAEA
AAAAABAA8f8ZAgAAAAQAAAAAAAAQAPH/MAIAAAAAAgAAAAAAEADx/wBzdGFydC5vAGJlZ2luAF9jbGVhcl9ic3MubwAuZG9fY2xlYXJfYnNzX3N0YXJ0AC5kb19jbGVhcl9ic3NfbG9vcABzaW5lLmluby5jcHAA
X19TUF9IX18AX19TUF9MX18AX19TUkVHX18AX190bXBfcmVnX18AX196ZXJvX3JlZ19fAF9fZGF0YV9sb2FkX3N0YXJ0AF9fdW11bGhpc2kzAF9fREFUQV9SRUdJT05fTEVOR1RIX18AX190cmFtcG9saW5lc19z
dGFydABfZXRleHQAX19kYXRhX2xvYWRfZW5kAF9fdHJhbXBvbGluZXNfZW5kAF9fZHRvcnNfZW5kAF9fYnNzX2VuZABfX211bHVoaXNpMwB3YXZlAF9fTE9DS19SRUdJT05fTEVOR1RIX18AcGhhc2UAX19kb19j
bGVhcl9ic3MAX192ZWN0b3JzAF9fbXVsc2kzAF9fU0lHTkFUVVJFX1JFR0lPTl9MRU5HVEhfXwBfX2N0b3JzX3N0YXJ0AF9fYnNzX3N0YXJ0AG1haW4AX19EQVRBX1JFR0lPTl9PUklHSU5fXwBfX3ZlY3Rvcl85
AF9fVVNFUl9TSUdOQVRVUkVfUkVHSU9OX0xFTkdUSF9fAHN0ZXAAX19kdG9yc19zdGFydABfX2N0b3JzX2VuZABfZWRhdGEAX19FRVBST01fUkVHSU9OX0xFTkdUSF9fAF9fRlVTRV9SRUdJT05fTEVOR1RIX18A
X19URVhUX1JFR0lPTl9MRU5HVEhfXwAALnN5bXRhYgAuc3RydGFiAC5zaHN0cnRhYgAuZGF0YQAudGV4dAAuYnNzAC5kZWJ1Z19pbmZvAC5kZWJ1Z19hYmJyZXYALmRlYnVnX2xpbmUALmRlYnVnX3N0cgAAAAAA
AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAGwAAAAEAAAADAAAAAAGAAMICAAAAAAAAAAAAAAAAAAABAAAAAAAAACEAAAABAAAABgAAAAAAAAB0AAAATgIAAAAAAAAAAAAAAgAAAAAAAAAnAAAA
CAAAAAMAAAAAAYAAwgIAAAgBAAAAAAAAAAAAAAEAAAAAAAAALAAAAAEAAAAAAAAAAAAAAMICAAAaBAAAAAAAAAAAAAABAAAAAAAAADgAAAABAAAAAAAAAAAAAADcBgAACAEAAAAAAAAAAAAAAQAAAAAAAABGAAAA
AQAAAAAAAAAAAAAA5AcAAEoDAAAAAAAAAAAAAAEAAAAAAAAAUgAAAAEAAAAwAAAAAAAAAC4LAABQAQAAAAAAAAAAAAABAAAAAQAAABEAAAADAAAAAAAAAAAAAADnEQAAXQAAAAAAAAAAAAAAAQAAAAAAAAABAAAA
AgAAAAAAAAAAAAAAgAwAACADAAAKAAAAFQAAAAQAAAAQAAAACQAAAAMAAAAAAAAAAAAAAKAPAABHAgAAAAAAAAAAAAABAAAAAAAAAA==
)_";

// The processor alone, with nothing at its pins, until its program has put 0x5A into the last cells of its memory.
struct Bare {
    NoPins      pins;
    ScriptError e;
    Avr         chip{pins};
    bool        done = false;
    explicit Bare(const char* code) {
        pins.t1 = 1e9;
        if (!chip.load(code, e)) return;
        chip.start(0.0);
        for (int k = 1; k < 6000 && !done && !chip.ended(); ++k) chip.run(0.01 * k), done = chip.memory(0x8f0) == 0x5a;
    }
};

// What an instruction makes of its operands and of the flags, by the formulas of the manual.
struct Alu {
    enum { C = 1, Z = 2, N = 4, V = 8, S = 16, H = 32 };
    int        flags = 0, wide = 0;  // (wide: a product, in the registers 1 and 0)
    static int sign(int v) { return (v & 255) > 127 ? (v & 255) - 256 : v & 255; }
    int        ends(int r, bool over) {  // of eight bits
        const bool minus = (r & 128) != 0;
        flags = (flags & (C | H)) | ((r & 255) == 0 ? Z : 0) | (minus ? N : 0) | (over ? V : 0) | (minus != over ? S : 0);
        return r & 255;
    }
    int carry(int r, bool out) { return flags = (flags & ~C) | (out ? C : 0), r; }
    int add(int a, int b, int c) {
        const int s = sign(a) + sign(b) + c, r = ends(a + b + c, s > 127 || s < -128);
        flags = (flags & ~H) | ((a & 15) + (b & 15) + c > 15 ? H : 0);
        return carry(r, a + b + c > 255);
    }
    int sub(int a, int b, int c, bool keeps = false) {  // (keeps: Z only goes, so that a longer number is 0 only as a whole)
        const int was = flags & Z, s = sign(a) - sign(b) - c, r = ends(a - b - c, s > 127 || s < -128);
        flags = (flags & ~H) | ((a & 15) < (b & 15) + c ? H : 0);
        if (keeps && !was) flags &= ~Z;
        return carry(r, a < b + c);
    }
    int right(int a, int top) {  // by one place
        const int r = a / 2 + top;
        return ends(r, ((r & 128) != 0) != ((a & 1) != 0)), carry(r, (a & 1) != 0);
    }
    int times(int a, int b, int twice, int keep) {
        const int p = a * b;
        wide  = (p * twice) & 0xffff;
        flags = (flags & ~(C | Z)) | (p & 0x8000 ? C : 0) | (wide == 0 ? Z : 0);
        return keep;
    }
    int pair(int w, int k) {  // two registers and a small number
        const int s = (w > 32767 ? w - 65536 : w) + k, r = (w + k) & 0xffff;
        const bool minus = (r & 0x8000) != 0, over = s > 32767 || s < -32768;
        flags = (flags & H) | (r == 0 ? Z : 0) | (minus ? N : 0) | (over ? V : 0) | (minus != over ? S : 0) | (w + k > 65535 || w + k < 0 ? C : 0);
        return r;
    }
};
struct Sum {
    int  a = 1, b = 0;
    void take(int v) { a = ((a << 1 | a >> 15) ^ v) & 0xffff, b = (b + a) & 0xffff; }
};

void testInstructions() {
    using Does = int (*)(Alu&, int, int);
    static const std::pair<const char*, Does> kTwo[] = {
        {"add", [](Alu& x, int a, int b) { return x.add(a, b, 0); }}, {"adc", [](Alu& x, int a, int b) { return x.add(a, b, x.flags & 1); }},
        {"sub", [](Alu& x, int a, int b) { return x.sub(a, b, 0); }}, {"sbc", [](Alu& x, int a, int b) { return x.sub(a, b, x.flags & 1, true); }},
        {"cp", [](Alu& x, int a, int b) { return x.sub(a, b, 0), a; }}, {"cpc", [](Alu& x, int a, int b) { return x.sub(a, b, x.flags & 1, true), a; }},
        {"and", [](Alu& x, int a, int b) { return x.ends(a & b, false); }}, {"or", [](Alu& x, int a, int b) { return x.ends(a | b, false); }},
        {"eor", [](Alu& x, int a, int b) { return x.ends(a ^ b, false); }}, {"mul", [](Alu& x, int a, int b) { return x.times(a, b, 1, a); }},
        {"muls", [](Alu& x, int a, int b) { return x.times(Alu::sign(a), Alu::sign(b), 1, a); }}, {"mulsu", [](Alu& x, int a, int b) { return x.times(Alu::sign(a), b, 1, a); }},
        {"fmul", [](Alu& x, int a, int b) { return x.times(a, b, 2, a); }}, {"fmuls", [](Alu& x, int a, int b) { return x.times(Alu::sign(a), Alu::sign(b), 2, a); }},
        {"fmulsu", [](Alu& x, int a, int b) { return x.times(Alu::sign(a), b, 2, a); }}, {"mov", [](Alu&, int, int b) { return b; }},
    };
    static const std::pair<const char*, Does> kOne[] = {
        {"com", [](Alu& x, int a, int) { return x.carry(x.ends(255 - a, false), true); }}, {"neg", [](Alu& x, int a, int) { return x.sub(0, a, 0); }},
        {"swap", [](Alu&, int a, int) { return (a & 15) * 16 + a / 16; }}, {"inc", [](Alu& x, int a, int) { return x.ends(a + 1, a == 127); }},
        {"dec", [](Alu& x, int a, int) { return x.ends(a - 1, a == 128); }}, {"asr", [](Alu& x, int a, int) { return x.right(a, a & 128); }},
        {"lsr", [](Alu& x, int a, int) { return x.right(a, 0); }}, {"ror", [](Alu& x, int a, int) { return x.right(a, x.flags & 1 ? 128 : 0); }},
    };
    struct Fixed {
        const char*      name;
        Does             does;
        std::vector<int> numbers;
    };
    static const Fixed kFixed[] = {
        {"subi", [](Alu& x, int a, int k) { return x.sub(a, k, 0); }, {0, 1, 127, 128, 255}}, {"sbci", [](Alu& x, int a, int k) { return x.sub(a, k, x.flags & 1, true); }, {0, 1, 127, 128, 255}},
        {"cpi", [](Alu& x, int a, int k) { return x.sub(a, k, 0), a; }, {0, 16, 128, 255}}, {"andi", [](Alu& x, int a, int k) { return x.ends(a & k, false); }, {0, 0x81, 0xff}},
        {"ori", [](Alu& x, int a, int k) { return x.ends(a | k, false); }, {0, 0x18, 0x80}},
    };
    Bare        b(kAluCode);
    std::string bad = b.done ? "" : " it does not come to an end: " + b.e.text + b.chip.wrong().text;
    int         at = 0x100, many = 0;
    long long   cases = 0;
    const auto  compare = [&](const std::string& name, const Sum& s) {
        const int a = b.chip.memory(at) | b.chip.memory(at + 1) << 8, c = b.chip.memory(at + 2) | b.chip.memory(at + 3) << 8;
        if (a != s.a || c != s.b) bad += " " + name;
        at += 4, ++many;
    };
    for (const auto& [name, does] : kTwo) {
        Sum s;
        for (int k = 0; k < 4 * 65536; ++k) {
            Alu x;
            x.flags = k & 3;
            const int r = does(x, k >> 10, k >> 2 & 255);
            for (int v : {r, x.flags, x.wide & 255, x.wide >> 8}) s.take(v);
        }
        cases += 4 * 65536, compare(name, s);
    }
    const auto one = [&](const std::string& name, Does does, int number) {
        Sum s;
        for (int k = 0; k < 256 * 64; ++k) {
            Alu x;
            x.flags = k & 63;
            const int r = does(x, k >> 6, number);
            s.take(r), s.take(x.flags);
        }
        cases += 256 * 64, compare(name, s);
    };
    for (const auto& [name, does] : kOne) one(name, does, 0);
    for (const Fixed& f : kFixed)
        for (int n : f.numbers) one(say("%s %d", f.name, n), f.does, n);
    for (int way : {1, -1})
        for (int n : {0, 1, 33, 63}) {
            Sum s;
            for (int w = 0; w < 65536; ++w) {
                Alu x;
                x.flags = w >> 8 & 63;
                const int r = x.pair(w, way * n);
                for (int v : {r & 255, r >> 8, x.flags}) s.take(v);
            }
            cases += 65536, compare(say("%s %d", way > 0 ? "adiw" : "sbiw", n), s);
        }
    result(bad.empty(), "Machine code calculates as the manual says", bad.empty() ? say("%d instructions, %lld results with their flags", many, cases) : "wrong:" + bad);
}

void testOtherInstructions() {
    // What each piece of code in times.S leaves behind: its cycles, the registers 18, 19, 24 and 25, the low halves of X, Y and Z, the flags.
    // (Before it they are 12 34 FF 10, 88 88 88, 0; and the bytes from 180 on are A0 A1 A2 ...)
    struct Row {
        const char* what;
        int         cycles, r18, r19, r24, r25, x, y, z, flags;
    };
    static const int kAny = -1;
    static const Row kRows[] = {
        {"nothing", 0, 0x12, 0x34, 0xff, 0x10, 0x88, 0x88, 0x88, 0},
        {"nop", 1, 0x12, 0x34, 0xff, 0x10, 0x88, 0x88, 0x88, 0},
        {"movw", 1, 0xff, 0x10, 0xff, 0x10, 0x88, 0x88, 0x88, 0},
        {"ld X", 2, 0xa8, 0x34, 0xff, 0x10, 0x88, 0x88, 0x88, 0},
        {"ld X+", 2, 0xa8, 0x34, 0xff, 0x10, 0x89, 0x88, 0x88, 0},
        {"ld -X", 2, 0xa7, 0x34, 0xff, 0x10, 0x87, 0x88, 0x88, 0},
        {"ld Y+", 2, 0xa8, 0x34, 0xff, 0x10, 0x88, 0x89, 0x88, 0},
        {"ld -Y", 2, 0xa7, 0x34, 0xff, 0x10, 0x88, 0x87, 0x88, 0},
        {"ldd Y+5", 2, 0xad, 0x34, 0xff, 0x10, 0x88, 0x88, 0x88, 0},
        {"ld Z+", 2, 0xa8, 0x34, 0xff, 0x10, 0x88, 0x88, 0x89, 0},
        {"ld -Z", 2, 0xa7, 0x34, 0xff, 0x10, 0x88, 0x88, 0x87, 0},
        {"ldd Z+7", 2, 0xaf, 0x34, 0xff, 0x10, 0x88, 0x88, 0x88, 0},
        {"lds", 2, 0xa3, 0x34, 0xff, 0x10, 0x88, 0x88, 0x88, 0},
        {"st X+", 4, 0x34, 0x34, 0xff, 0x10, 0x88, 0x88, 0x88, 0},
        {"st -X", 4, 0x34, 0x34, 0xff, 0x10, 0x87, 0x88, 0x88, 0},
        {"st Y+", 4, 0x34, 0x34, 0xff, 0x10, 0x88, 0x89, 0x88, 0},
        {"st -Y", 4, 0x34, 0x34, 0xff, 0x10, 0x88, 0x87, 0x87, 0},
        {"std Y+3", 4, 0x34, 0x34, 0xff, 0x10, 0x88, 0x88, 0x88, 0},
        {"st Z+", 4, 0x34, 0x34, 0xff, 0x10, 0x88, 0x88, 0x89, 0},
        {"st -Z", 4, 0x34, 0x34, 0xff, 0x10, 0x87, 0x88, 0x87, 0},
        {"std Z+4", 4, 0x34, 0x34, 0xff, 0x10, 0x88, 0x88, 0x88, 0},
        {"sts", 4, 0x34, 0x34, 0xff, 0x10, 0x88, 0x88, 0x88, 0},
        {"push, pop", 4, 0x34, 0x34, 0xff, 0x10, 0x88, 0x88, 0x88, 0},
        {"lpm Z+", 8, 0x3c, 0xc3, 0xff, 0x10, 0x88, 0x88, 0x03, 0},
        {"lpm", 6, 0x3c, 0x34, 0xff, 0x10, 0x88, 0x88, 0x02, 0},
        {"rjmp", 2, 0x12, 0x34, 0xff, 0x10, 0x88, 0x88, 0x88, 0},
        {"jmp", 3, 0x12, 0x34, 0xff, 0x10, 0x88, 0x88, 0x88, 0},
        {"rcall, ret", 10, 0x07, 0x34, 0xff, 0x10, 0x88, 0x88, 0x88, 0},
        {"call, ret", 11, 0x07, 0x34, 0xff, 0x10, 0x88, 0x88, 0x88, 0},
        {"ijmp", 4, 0x12, 0x34, 0xff, 0x10, 0x88, 0x88, kAny, 0},
        {"icall, ret", 12, 0x07, 0x34, 0xff, 0x10, 0x88, 0x88, kAny, 0},
        {"reti, cli", 10, 0x12, 0x34, 0xff, 0x10, 0x88, 0x88, 0x88, 0},
        {"brcs, taken", 3, 0x12, 0x34, 0xff, 0x10, 0x88, 0x88, 0x88, 1},
        {"brcs, not taken", 3, 0x00, 0x34, 0xff, 0x10, 0x88, 0x88, 0x88, 0},
        {"brbc, brbs", 4, 0x12, 0x34, 0xff, 0x10, 0x88, 0x88, 0x88, 2},
        {"sbrc skips one word", 2, 0x12, 0x34, 0xff, 0x10, 0x88, 0x88, 0x88, 0},
        {"sbrc does not skip", 2, 0x00, 0x34, 0xff, 0x10, 0x88, 0x88, 0x88, 0},
        {"sbrs does not skip", 3, 0xa1, 0x34, 0xff, 0x10, 0x88, 0x88, 0x88, 0},
        {"sbrc skips two words", 3, 0x12, 0x34, 0xff, 0x10, 0x88, 0x88, 0x88, 0},
        {"cpse does not skip", 2, 0x00, 0x34, 0xff, 0x10, 0x88, 0x88, 0x88, 0},
        {"cpse skips one word", 2, 0x12, 0x34, 0xff, 0x10, 0x88, 0x88, 0x88, 0},
        {"cpse skips two words", 3, 0x12, 0x34, 0xff, 0x10, 0x88, 0x88, 0x88, 0},
        {"sbi, cbi", 8, 0x48, 0x40, 0xff, 0x10, 0x88, 0x88, 0x88, 0},
        {"sbic skips one word", 2, 0x12, 0x34, 0xff, 0x10, 0x88, 0x88, 0x88, 0},
        {"sbis does not skip", 2, 0x00, 0x34, 0xff, 0x10, 0x88, 0x88, 0x88, 0},
        {"sbic skips two words", 3, 0x12, 0x34, 0xff, 0x10, 0x88, 0x88, 0x88, 0},
        {"out, in", 2, 0x34, 0x34, 0xff, 0x10, 0x88, 0x88, 0x88, 0},
        {"bst, bld", 2, 0x12, 0x35, 0xff, 0x10, 0x88, 0x88, 0x88, 0x40},
        {"adiw, sbiw", 4, 0x12, 0x34, 0xff, 0x10, 0x91, 0x88, 0x7f, 0},
        {"mul", 3, 0xa8, 0x03, 0xff, 0x10, 0x88, 0x88, 0x88, 0},
        {"the flags one by one", 16, 0x7f, 0x00, 0xff, 0x10, 0x88, 0x88, 0x88, 0},
        {"wdr", 1, 0x12, 0x34, 0xff, 0x10, 0x88, 0x88, 0x88, 0},
    };
    Bare        b(kTimesCode);
    std::string bad = b.done ? "" : " it does not come to an end: " + b.e.text + b.chip.wrong().text;
    int         at  = 0x200;
    for (const Row& r : kRows) {
        const int want[10] = {r.cycles, r.r18, r.r19, r.r24, r.r25, r.x, r.y, r.z, r.flags, 0xfd};  // (the last one: where the stack is, inside the call)
        for (int k = 0; k < 10; ++k)
            if (want[k] != kAny && b.chip.memory(at + k) != want[k]) bad += say(" %s: %s is %02X, not %02X;", r.what, std::array<const char*, 10>{"cycles", "r18", "r19", "r24", "r25", "X", "Y", "Z", "flags", "stack"}[static_cast<size_t>(k)], b.chip.memory(at + k), want[k]);
        at += 10;
    }
    result(bad.empty(), "Loads, jumps, skips and their cycles", bad.empty() ? say("%d pieces of code", static_cast<int>(std::size(kRows))) : bad);
}

// Timers, the converter, the three ports, interrupts, the EEPROM, the watchdog and sleep: ports.cpp says what it finds.
void testChipPorts() {
    BusRig r(Is::Uno, kPortsCode);
    r.chip(Is::Memory, "U1").join("PC1.~3", "PULSES").join("PC1.8", "PULSES").join("PC1.4", "TURNS").join("PC1.2", "TURNS").join("PC1.~11", "LOOP").join("PC1.12", "LOOP");
    r.part(Is::Button, "S1").join("S1.1", "KEY").join("S1.2", "GND").join("PC1.~5", "KEY");
    r.part(Is::Resistor, "R1", {{"ohms", 1000.0}}).join("R1.1", "VDD").join("R1.2", "HALF").join("PC1.A0", "HALF");
    r.part(Is::Resistor, "R2", {{"ohms", 2000.0}}).join("R2.1", "HALF").join("R2.2", "GND");
    Sheet s = r.done();
    Live  l;
    l.window(0.02), l.update(s);
    Computer* const pc = l.computer(placeOf(s, "PC1"));
    const auto      until = [&](const char* what, double most) {
        while (l.time() < most && l.error().empty() && pc->program().printed().find(what) == std::string::npos) l.run(1e-3, kPatience);
    };
    until("again", 0.3), l.run(2e-3, kPatience);
    pc->type("x");
    until("heard", 0.5), l.run(0.05, kPatience);
    partOf(s, "S1").pressed = true;
    l.update(s), l.run(0.02, kPatience);
    struct Row {
        const char* name;
        double      want, within;
    };
    static const Row kRows[] = {
        {"tick", 16000, 3}, {"high", 512, 0}, {"period", 2048, 0}, {"adc", 1024.0 * 2.0 / 3.0 - 0.5, 1}, {"ticks", 14, 1}, {"bandgap", 225, 1}, {"spi", 0xa5, 0}, {"cycles", 8.5, 0.5},
        {"start", 0x08, 0}, {"nobody", 0x20, 0}, {"there", 0x18, 0}, {"taken", 0x28, 0}, {"restart", 0x10, 0}, {"first", 0x5a, 0}, {"second", 0xc3, 0}, {"last", 0x58, 0}, {"falls", 5, 0},
        {"wrote", 77, 0}, {"ms", 3.5, 0.5}, {"again", 77, 0}, {"heard", 'x', 0}, {"woken", 1, 0}, {"ms", 0.5, 0.5},
    };
    std::string       bad = l.error(), said = pc->program().printed();
    size_t            at = 0;
    for (const Row& w : kRows) {
        const std::string name = std::string(w.name) + " ";
        const size_t      k    = said.find("\n" + name, at) != std::string::npos ? said.find("\n" + name, at) + 1 : said.compare(0, name.size(), name) == 0 && at == 0 ? 0 : std::string::npos;
        if (k == std::string::npos) {
            bad += " " + name + "is missing;";
            continue;
        }
        const double got = std::atof(said.c_str() + k + name.size());
        if (std::fabs(got - w.want) > w.within + 1e-9) bad += say(" %s is %g, not %g;", w.name, got, w.want);
        at = k + name.size() - 1;
    }
    result(bad.empty(), "Timers, converter, ports, interrupts, EEPROM, watchdog and sleep of the chip", bad.empty() ? say("%d things as the data sheet has them, in a circuit, %.3f s of it", static_cast<int>(std::size(kRows)), l.time()) : bad + " It said: " + said);
}

std::string outOf64(const char* text) {
    std::string r;
    int         bits = 0, held = 0;
    for (const char* c = text; *c; ++c) {
        const char* const kAll = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        const char* const p    = std::strchr(kAll, *c);
        if (!p) continue;
        held = (held << 6 | static_cast<int>(p - kAll)) & 0xfffff, bits += 6;
        if (bits >= 8) bits -= 8, r += static_cast<char>(held >> bits & 255);
    }
    return r;
}

// What a compiler has written, and that sketch and code belong together.
void testCompiled() {
    std::string       bad, code, wrong;
    const std::string elf  = outOf64(kSineElf);
    Sheet             s    = exampleNamed("sine")->make();
    Part&             uno  = partOf(s, "UNO1");
    const auto        kept = [&] { return codeOf(uno.is, uno.text, uno.files); };
    if (!looksLikeElf(elf) || !codeOfElf(elf, "sine.ino", code, wrong)) bad += " it cannot be read: " + wrong + ";";
    else if (!kept() || *kept() != codeHead(uno.is, uno.text, uno.files) + code) bad += " the ready circuit has other code than its compiler wrote;";
    // The code is of no use any more when the sketch is another one, or a file beside it; and good again when that is taken back.
    const std::string text = uno.text;
    if (lacksCode(uno)) bad += " its code is said to be missing;";
    uno.text += " ";
    if (!lacksCode(uno)) bad += " a changed sketch keeps its old code;";
    uno.text = text, uno.files.put("more.h", "int x;");
    if (!lacksCode(uno)) bad += " a new header changes nothing;";
    uno.files.erase("more.h"), uno.files.put("notes.txt", "nothing");
    if (lacksCode(uno)) bad += " a file that no compiler reads makes the code useless;";
    // Damaged files are refused or read, but nothing goes wrong.
    std::mt19937 dice(7);
    int          read = 0, runs = 0;
    for (int k = 0; k < 1500; ++k) {
        std::string x = elf;
        for (int n = 0, many = 1 + static_cast<int>(dice() % 6); n < many; ++n) x[dice() % (k % 3 == 0 ? 400 : x.size())] = static_cast<char>(k % 2 ? dice() & 255 : 255);
        if (k % 5 == 0) x.resize(dice() % x.size());
        std::string c, w;
        if (!codeOfElf(x, "sine.ino", c, w)) {
            if (w.empty()) bad += say(" damage %d is refused without a word;", k);
            continue;
        }
        ++read;
        NoPins      pins;
        ScriptError e;
        Avr         chip(pins);
        pins.t1 = 1e9;
        if (!chip.load(c, e)) continue;
        chip.start(0.0), chip.run(2e-3), chip.knows(), ++runs;
    }
    // The same with the text of the code.
    for (int k = 0; k < 1500; ++k) {
        std::string x = code;
        for (int n = 0, many = 1 + static_cast<int>(dice() % 4); n < many; ++n) x[dice() % x.size()] = static_cast<char>(k % 2 ? ' ' + dice() % 90 : '0' + dice() % 10);
        NoPins      pins;
        ScriptError e;
        Avr         chip(pins);
        pins.t1 = 1e9;
        if (chip.load(x, e)) chip.start(0.0), chip.run(2e-3), chip.knows(), ++runs;
        else if (e.text.empty()) bad += say(" damaged text %d is refused without a word;", k);
    }
    result(bad.empty(), "What a compiler has written is read, whole or damaged", bad.empty() ? say("%d bytes of ELF; of 3000 damaged files %d still ran", static_cast<int>(elf.size()), runs) : bad + say(" (%d read)", read));
}

// ---- Files -------------------------------------------------------------------------------------------------------------------------------
struct WithFiles {
    const char*   name;
    Language      language;
    std::vector<std::pair<const char*, const char*>> files;  // the first one is the program itself
    const char*   prints;
};
const std::vector<WithFiles>& withFiles() {
    static const std::vector<WithFiles> all = {
        {"files", Language::Python,
         {{"main.py", R"_(import os, json, io
def tries(f):
    try:
        print("fine", f())
    except Exception as e:
        print(type(e).__name__, e)
with open("words.txt") as f:
    print(repr(f.read()))
f = open("words.txt")
print(repr(f.readline()), f.tell())
print(f.readlines(), repr(f.read()), repr(f.readline()))
f.seek(0)
for n, line in enumerate(f):
    print(n, repr(line), line.strip())
f.close()
print(f.closed, f.name, f.mode)
tries(lambda: f.read())
tries(lambda: open("nowhere.txt"))
tries(lambda: open("words.txt", "z"))
tries(lambda: open("words.txt").write("x"))
tries(lambda: open("new.txt", "w").read())
with open("log.txt", "w") as f:
    print(f.write("one\n"), f.write("tw\u00f6\n"))
    f.writelines(["a\n", "b\n"])
    print("printed", 3, 4.5, file=f)
    print("no end", end="|", file=f)
print(open("log.txt", encoding="utf-8").read())
with open("log.txt", "a") as f:
    f.write("more\n")
print(open("log.txt", encoding="utf-8").read().split("\n"))
with open("bin.dat", "wb") as f:
    print(f.write(bytes([1, 2, 3, 250])), f.write(b"xyz"))
b = open("bin.dat", "rb").read()
print(b, len(b), list(b))
with open("bin.dat", "r+b") as f:
    f.seek(2); f.write(b"\xff\xfe"); f.seek(0, 2); print(f.tell()); f.seek(-2, 2); print(f.read())
    buf = bytearray(4); f.seek(0); print(f.readinto(buf), buf)
tries(lambda: open("bin.dat", "rb").write(b"1"))
tries(lambda: open("bin.dat", "wb").write("text"))
tries(lambda: open("x.txt", "w").write(5))
print(sorted(os.listdir()))
print(os.path.exists("log.txt"), os.path.exists("nolog.txt"), os.path.isfile("log.txt"), os.path.isdir("log.txt"), os.path.getsize("log.txt"))
os.rename("log.txt", "old.txt"); print(os.path.exists("log.txt"), os.path.exists("old.txt"))
os.remove("old.txt"); tries(lambda: os.remove("old.txt"))
print(os.path.join("a", "b.txt"), os.path.basename("/x/y/z.py"), os.path.dirname("/x/y/z.py"), os.path.splitext("a/b.tar.gz"))
os.makedirs("logs", exist_ok=True)
with open("logs/one.txt", "w") as f: f.write("in a folder")
print(os.listdir("logs"), os.path.isdir("logs"), open("logs/one.txt").read())
s = io.StringIO(); s.write("in memory "); print("printed", file=s); print(repr(s.getvalue()))
s = io.StringIO("l1\nl2\n"); print([x for x in s])
b = io.BytesIO(b"abc"); print(b.read(2), b.read(), b.getvalue())
with open("chars.txt", "w", encoding="utf-8") as f: f.write("\u00e4\u00f6\u00fc\u20ac\U0001F600z")
with open("chars.txt", encoding="utf-8") as f: print(f.read(3) == "\u00e4\u00f6\u00fc", f.read(1) == "\u20ac", len(f.read()))
tries(lambda: open("x.txt", "x"))
with open("w.txt", "w+") as f:
    f.write("12345"); f.seek(1); print(f.read(2)); f.seek(0); f.write("ab"); f.seek(0); print(f.read())
)_"},
          {"words.txt", R"_(alpha
beta

gamma without an end)_"}},
         R"_('alpha\nbeta\n\ngamma without an end'
'alpha\n' 6
['beta\n', '\n', 'gamma without an end'] '' ''
0 'alpha\n' alpha
1 'beta\n' beta
2 '\n' 
3 'gamma without an end' gamma without an end
True words.txt r
ValueError I/O operation on closed file.
FileNotFoundError [Errno 2] No such file or directory: 'nowhere.txt'
ValueError invalid mode: 'z'
UnsupportedOperation not writable
UnsupportedOperation not readable
4 4
one
twö
a
b
printed 3 4.5
no end|
['one', 'twö', 'a', 'b', 'printed 3 4.5', 'no end|more', '']
4 3
b'\x01\x02\x03\xfaxyz' 7 [1, 2, 3, 250, 120, 121, 122]
7
b'yz'
4 bytearray(b'\x01\x02\xff\xfe')
UnsupportedOperation write
TypeError a bytes-like object is required, not 'str'
TypeError write() argument must be str, not int
['bin.dat', 'log.txt', 'main.py', 'new.txt', 'words.txt', 'x.txt']
True False True False 39
False True
FileNotFoundError [Errno 2] No such file or directory: 'old.txt'
a/b.txt z.py /x/y ('a/b.tar', '.gz')
['one.txt'] True in a folder
'in memory printed\n'
['l1\n', 'l2\n']
b'ab' b'c' b'abc'
True True 2
FileExistsError [Errno 17] File exists: 'x.txt'
23
ab345
)_"},
        {"JSON", Language::Python,
         {{"main.py", R"_(import json
c = json.load(open("conf.json", encoding="utf-8"))
print(c["name"], c["gains"], c["on"], c["none"], len(c["text"]), c["deep"])
print(json.dumps(c))
print(json.dumps(c, indent=2, sort_keys=True))
print(json.dumps(c, separators=(",", ":")))
print(json.dumps({"a": (1, 2), 3: 4.0, None: False, True: "x", 1.5: [None]}))
print(json.dumps([]), json.dumps({}), json.dumps([[], {}], indent=1), json.dumps("\x01\x7f\\/"))
print(json.dumps(float("inf")), json.dumps(1e100), json.dumps(-0.0), json.dumps(123456789012))
for t in ['{"a": 1,}', '[1, 2', '{"a" 1}', '', 'nul', '"abc', '[1 2]', '01', '1.', '-', '{"a": 1} x', '"\\q"', '[1,\n 2,\n x]', '{1: 2}', '"a\tb"']:
    try:
        print(repr(t), json.loads(t))
    except json.JSONDecodeError as e:
        print(repr(t), "->", e)
    except ValueError as e:
        print(repr(t), "=>", e)
print(json.loads('[1.5e3, -0.25, 1E2, 0, -7, true, false, null, "\\u20ac", 12345678901234]'))
print(json.loads(b'{"k": [1, 2]}'), json.loads("  [ ]  "), json.loads('{ }'))
try:
    json.dumps({"x": {1, 2}})
except TypeError as e:
    print(e)
try:
    json.dumps({(1, 2): 3})
except TypeError as e:
    print(e)
try:
    json.loads(5)
except TypeError as e:
    print(e)
with open("out.json", "w") as f:
    json.dump({"p": [1, 2.5, "x"], "q": {"r": None}}, f, indent=4)
print(open("out.json").read())
print(json.dumps("\u00e9\u20ac\U0001F600"), json.dumps("\u00e9\u20ac", ensure_ascii=False) == '"\u00e9\u20ac"')
)_"},
          {"conf.json", R"_({"name": "pendulum", "gains": [1.5, -2, 3e2], "on": true, "none": null, "text": "a\u00e9\n\t\"q\" \ud83d\ude00", "deep": {"x": {"y": []}}})_"}},
         R"_(pendulum [1.5, -2, 300.0] True None 9 {'x': {'y': []}}
{"name": "pendulum", "gains": [1.5, -2, 300.0], "on": true, "none": null, "text": "a\u00e9\n\t\"q\" \ud83d\ude00", "deep": {"x": {"y": []}}}
{
  "deep": {
    "x": {
      "y": []
    }
  },
  "gains": [
    1.5,
    -2,
    300.0
  ],
  "name": "pendulum",
  "none": null,
  "on": true,
  "text": "a\u00e9\n\t\"q\" \ud83d\ude00"
}
{"name":"pendulum","gains":[1.5,-2,300.0],"on":true,"none":null,"text":"a\u00e9\n\t\"q\" \ud83d\ude00","deep":{"x":{"y":[]}}}
{"a": [1, 2], "3": 4.0, "null": false, "true": "x", "1.5": [null]}
[] {} [
 [],
 {}
] "\u0001\u007f\\/"
Infinity 1e+100 -0.0 123456789012
'{"a": 1,}' -> Expecting property name enclosed in double quotes: line 1 column 9 (char 8)
'[1, 2' -> Expecting ',' delimiter: line 1 column 6 (char 5)
'{"a" 1}' -> Expecting ':' delimiter: line 1 column 6 (char 5)
'' -> Expecting value: line 1 column 1 (char 0)
'nul' -> Expecting value: line 1 column 1 (char 0)
'"abc' -> Unterminated string starting at: line 1 column 1 (char 0)
'[1 2]' -> Expecting ',' delimiter: line 1 column 4 (char 3)
'01' -> Extra data: line 1 column 2 (char 1)
'1.' -> Extra data: line 1 column 2 (char 1)
'-' -> Expecting value: line 1 column 1 (char 0)
'{"a": 1} x' -> Extra data: line 1 column 10 (char 9)
'"\\q"' -> Invalid \escape: line 1 column 2 (char 1)
'[1,\n 2,\n x]' -> Expecting value: line 3 column 2 (char 9)
'{1: 2}' -> Expecting property name enclosed in double quotes: line 1 column 2 (char 1)
'"a\tb"' -> Invalid control character at: line 1 column 3 (char 2)
[1500.0, -0.25, 100.0, 0, -7, True, False, None, '€', 12345678901234]
{'k': [1, 2]} [] {}
Object of type set is not JSON serializable
keys must be str, int, float, bool or None, not tuple
the JSON object must be str, bytes or bytearray, not int
{
    "p": [
        1,
        2.5,
        "x"
    ],
    "q": {
        "r": null
    }
}
"\u00e9\u20ac\ud83d\ude00" True
)_"},
        {"CSV, logging and others", Language::Python,
         {{"main.py", R"_(import csv, io, logging, sys, traceback
from dataclasses import dataclass, field, asdict, astuple, replace, fields
from enum import Enum, IntEnum, auto
from pathlib import Path
from typing import List, Optional, Dict
from types import SimpleNamespace
with open("data.csv", newline="") as f:
    for row in csv.reader(f): print(row)
with open("data.csv", newline="") as f:
    for r in csv.DictReader(f): print(r["time"], r["name"], r)
s = io.StringIO()
w = csv.writer(s)
w.writerow(["a", 1, 2.5, None, "x,y", 'q"q', "line\nbreak", ""]); w.writerows([[1, 2], ["", "z"], [""]])
print(repr(s.getvalue()))
print(list(csv.reader(io.StringIO(s.getvalue()))))
s = io.StringIO(); w = csv.DictWriter(s, fieldnames=["t", "v"]); w.writeheader(); w.writerow({"t": 1, "v": "a;b"}); w.writerow({"t": 2}); print(repr(s.getvalue()))
print(list(csv.reader(["1;2;'3;4'"], delimiter=";", quotechar="'")), list(csv.reader(["a, b"], skipinitialspace=True)))
s = io.StringIO(); csv.writer(s, delimiter="\t", quoting=csv.QUOTE_ALL, lineterminator="\n").writerow([1, "b"]); print(repr(s.getvalue()))
@dataclass
class Point:
    x: float
    y: float = 0.0
    tags: List[str] = field(default_factory=list)
    def norm(self) -> float:
        return (self.x ** 2 + self.y ** 2) ** 0.5
p = Point(3, 4); q = Point(3, 4)
print(p, p == q, p.norm(), asdict(p), astuple(p), replace(p, x=1), [f.name for f in fields(p)])
p.tags.append("a"); print(p.tags, q.tags, p == q)
try: Point()
except TypeError as e: print("TypeError", "missing" in str(e))
@dataclass(order=True, frozen=True)
class V:
    n: int
    name: str = field(default="v", compare=False)
print(sorted([V(3), V(1, "z"), V(2)]), V(1) == V(1, "other"), hash(V(1)) == hash(V(1)))
@dataclass
class P3(Point):
    z: float = 1.0
    total: Optional[float] = None
    def __post_init__(self): self.total = self.x + self.y + self.z
print(P3(1, 2, z=5))
class Colour(Enum):
    RED = 1
    GREEN = 2
    BLUE = auto()
    CRIMSON = 1
    def shout(self): return self.name + "!"
print(Colour.RED, repr(Colour.GREEN), Colour.BLUE.value, Colour.RED is Colour.CRIMSON, Colour(2), Colour["BLUE"], [c.name for c in Colour], Colour.RED.shout())
print(Colour.RED == Colour.RED, Colour.RED == 1, Colour.RED in {Colour.RED: 1}, isinstance(Colour.RED, Colour))
try: Colour(9)
except ValueError as e: print(e)
class Level(IntEnum):
    LOW = 1
    HIGH = 3
print(Level.LOW < Level.HIGH, Level.HIGH + 1, Level.HIGH == 3, [int(x) for x in Level], f"{Level.LOW}", max(Level))
path = Path("sub") / "deep.txt"
Path("sub").mkdir(exist_ok=True); print(path.write_text("hello"), path.read_text(), path.name, path.suffix, path.stem, path.exists(), Path("nope").exists(), sorted(x.name for x in Path("sub").iterdir()))
path.unlink(); print(path.exists(), Path("a/b.tar.gz").with_suffix(".zip").name, len(list(Path(".").glob("*.csv"))))
ns = SimpleNamespace(a=1, b="x"); ns.c = 3; print(ns, ns.a)
logging.basicConfig(stream=sys.stdout, level=logging.INFO, format="%(levelname)-8s %(name)s: %(message)s")
logging.debug("not seen"); logging.info("seen %d %s", 5, "x"); logging.getLogger("motor").warning("hot: %.1f", 80.25)
log = logging.getLogger("motor"); log.setLevel(logging.DEBUG); log.debug("now seen"); print(log.isEnabledFor(10), logging.getLevelName(30))
h = logging.FileHandler("app.log", mode="w"); h.setFormatter(logging.Formatter("%(levelname)s|%(message)s")); log.addHandler(h); log.error("to the file"); print(open("app.log").read())
try:
    {}["k"]
except KeyError:
    t = traceback.format_exc(); print(t.splitlines()[0], t.splitlines()[-1])
    log.exception("with trace") if False else None
)_"},
          {"data.csv", R"_(time,volts,name
0.0,1.25,"first, one"
0.5,2.5,second
1.0,3.75,"say ""hi"""
)_"}},
         R"_(['time', 'volts', 'name']
['0.0', '1.25', 'first, one']
['0.5', '2.5', 'second']
['1.0', '3.75', 'say "hi"']
0.0 first, one {'time': '0.0', 'volts': '1.25', 'name': 'first, one'}
0.5 second {'time': '0.5', 'volts': '2.5', 'name': 'second'}
1.0 say "hi" {'time': '1.0', 'volts': '3.75', 'name': 'say "hi"'}
'a,1,2.5,,"x,y","q""q","line\nbreak",\r\n1,2\r\n,z\r\n""\r\n'
[['a', '1', '2.5', '', 'x,y', 'q"q', 'line\nbreak', ''], ['1', '2'], ['', 'z'], ['']]
't,v\r\n1,a;b\r\n2,\r\n'
[['1', '2', '3;4']] [['a', 'b']]
'"1"\t"b"\n'
Point(x=3, y=4, tags=[]) True 5.0 {'x': 3, 'y': 4, 'tags': []} (3, 4, []) Point(x=1, y=4, tags=[]) ['x', 'y', 'tags']
['a'] [] False
TypeError True
[V(n=1, name='z'), V(n=2, name='v'), V(n=3, name='v')] True True
P3(x=1, y=2, tags=[], z=5, total=8)
Colour.RED <Colour.GREEN: 2> 3 True Colour.GREEN Colour.BLUE ['RED', 'GREEN', 'BLUE'] RED!
True False True True
9 is not a valid Colour
True 4 True [1, 3] 1 3
5 hello deep.txt .txt deep True False ['deep.txt']
False b.tar.zip 1
namespace(a=1, b='x', c=3) 1
INFO     root: seen 5 x
WARNING  motor: hot: 80.2
DEBUG    motor: now seen
True WARNING
ERROR    motor: to the file
ERROR|to the file

Traceback (most recent call last): KeyError: 'k'
)_"},
        {"modules", Language::Python,
         {{"main.py", R"_(import helper, tools
from helper import Counter, area as size
from tools.more import *
from tools import more as again, twice as double
import tools.more, os
c = Counter()
c.up()
print(c.up(), round(size(2), 3), helper.SCALE, __name__, helper.__name__, tools.more.__name__)
print(tools.VERSION, twice(4), again.twice is twice, double is twice, tools.more.LIMIT, "hidden" in globals(), tools.more.hidden)
helper.SCALE = 1
print(round(size(2), 3))
import helper as same
print(same is helper, same.SCALE, os.path.basename(__file__), os.path.basename(tools.more.__file__), os.path.basename(tools.__file__))
from tools.deep import low
print(low.up(), low.other(3))
import plain.leaf
print(plain.leaf.X)
try:
    helper.broken(1)
except ZeroDivisionError as e:
    print("caught", e)
try:
    import nothing_like_this
except ImportError as e:
    print(str(e)[:35])
try:
    from tools import nothing_like_that
except ImportError as e:
    print("ImportError")
)_"},
          {"helper.py", R"_(# a file of the program's own
import math
print("helper is read once")
SCALE = 3
def area(r):
    return math.pi * r * r * SCALE
class Counter:
    def __init__(self):
        self.n = 0
    def up(self):
        self.n += 1
        return self.n
def broken(x):
    return x / 0
if __name__ == "__main__":
    print("never")
)_"},
          {"tools/__init__.py", R"_(VERSION = "1.2"
from .more import twice
from . import more
assert more.LIMIT == 7
)_"},
          {"tools/more.py", R"_(__all__ = ["twice", "LIMIT"]
LIMIT = 7
hidden = 1
def twice(x):
    return 2 * x
)_"},
          {"tools/deep/__init__.py", R"_()_"},
          {"tools/deep/low.py", R"_(from .. import VERSION
from ..more import twice as t
from .side import other
def up():
    return VERSION, t(5)
)_"},
          {"tools/deep/side.py", R"_(def other(x):
    from ..more import LIMIT
    return x * LIMIT
)_"},
          {"plain/leaf.py", R"_(X = "a folder without an __init__.py"
)_"}},
         R"_(helper is read once
2 37.699 3 __main__ helper tools.more
1.2 8 True True 7 False 1
12.566
True 1 main.py more.py __init__.py
('1.2', 10) 21
a folder without an __init__.py
caught division by zero
No module named 'nothing_like_this'
ImportError
)_"},
        {"a sketch of several files", Language::Arduino,
         {{"sketch.ino", R"_(#include "table.h"
const int four = 4;
void setup() {
  Serial.begin(115200);
  for (int i = 0; i < kSteps; i++) { Serial.print(kTable[i]); Serial.print(' '); }
  Serial.println(twice(21));
  greet("second");
}
void loop() {}
)_"},
          {"second.ino", R"_(void greet(const char* who) { Serial.print("hello from the "); Serial.print(who); Serial.println(" tab"); }
)_"},
          {"table.h", R"_(#pragma once
const int kSteps = 4;
extern const unsigned char kTable[kSteps];
int twice(int x);
)_"},
          {"table.cpp", R"_(#include "table.h"
const unsigned char kTable[kSteps] = {0, 60, 120, 240};
int twice(int x) { return 2 * x; }
)_"}},
         R"_(0 60 120 240 42
hello from the second tab
)_"},
    };
    return all;
}
Ran runsWith(const WithFiles& p, double seconds, std::shared_ptr<Disk> disk = nullptr, const char* board = nullptr) {
    Files files;
    for (size_t k = 1; k < p.files.size(); ++k) files.put(p.files[k].first, p.files[k].second);
    NoPins      pins;
    Program     run;
    ScriptError e;
    Pace        pace;
    Ran         r;
    pace.intBits = p.language == Language::Arduino && (!board || std::strcmp(board, "ESP32") != 0) ? 16 : 32;
    if (board) pace.board = board;
    if (!disk) disk = std::make_shared<Disk>();
    if (!run.load(p.files[0].second, p.language, pins, pace, e, files, disk)) return r.mistake = e.text, r.line = e.line, r;
    run.start(0.0);
    for (int k = 1; k <= static_cast<int>(seconds * 1000.0) && !run.over(); ++k) {
        pins.t1 = 1e-3 * k;
        for (int guard = 0; run.clock() < pins.t1 && guard < 1000; ++guard) run.run(pins.t1);
        r.end = pins.t1;
    }
    r.printed = run.printed(), r.mistake = run.mistake().text, r.line = run.mistake().line;
    r.printed.erase(std::remove(r.printed.begin(), r.printed.end(), '\r'), r.printed.end());
    return r;
}
// Where two texts first differ.
std::string apart(const std::string& got, const std::string& want) {
    size_t at = 0, from = 0;
    int    line = 1;
    while (at < want.size() && at < got.size() && want[at] == got[at])
        if (want[at++] == '\n') ++line, from = at;
    if (at == want.size() && at == got.size()) return "";
    const auto here = [from](const std::string& s) { return "'" + s.substr(std::min(from, s.size()), s.find('\n', from) - from) + "'"; };
    return say(" line %d is ", line) + here(got) + ", not " + here(want);
}
void testFiles() {
    std::string bad;
    int         lines = 0;
    for (const WithFiles& p : withFiles()) {
        const Ran         ran = runsWith(p, 20.0);
        const std::string got = ran.printed.substr(0, ran.printed.rfind("(the program has ended"));
        if (const std::string d = apart(got, p.prints); !d.empty()) bad += std::string(" ") + p.name + ":" + d + " " + ran.mistake + ";";
        lines += static_cast<int>(std::count(got.begin(), got.end(), '\n'));
    }
    result(bad.empty(), "Programs of several files, and what they read and write", bad.empty() ? say("%d programs, %d lines", static_cast<int>(withFiles().size()), lines) : bad);

    // What a program has written stays when it runs again; the disk has an end; and a circuit is saved with its files.
    const auto disk = std::make_shared<Disk>();
    const WithFiles counts = {"counts", Language::Python, {{"main.py", "import os\nn = int(open('n.txt').read()) if os.path.exists('n.txt') else 0\nwith open('n.txt', 'w') as f:\n    f.write(str(n + 1))\nos.remove('given.txt') if os.path.exists('given.txt') else None\nprint(n, sorted(os.listdir()))\n"}, {"given.txt", "x"}}, ""};
    std::string     said;
    for (int k = 0; k < 3; ++k) said += runsWith(counts, 1.0, disk).printed;
    bad = apart(said, "0 ['main.py', 'n.txt']\n(the program has ended)\n1 ['main.py', 'n.txt']\n(the program has ended)\n2 ['main.py', 'n.txt']\n(the program has ended)\n");
    if (disk->gone.count("given.txt") == 0 || disk->written.count("n.txt") == 0 || *disk->written["n.txt"] != "3") bad += " the disk does not hold what was written;";
    const WithFiles full = {"full", Language::Python, {{"main.py", "f = open('big', 'wb')\ntry:\n    while True:\n        f.write(bytes(100000))\nexcept OSError as e:\n    print(e.errno, e)\n"}}, ""};
    if (const std::string d = apart(runsWith(full, 5.0).printed, "28 [Errno 28] No space left on device\n(the program has ended)\n"); !d.empty()) bad += " a full disk:" + d;
    Sheet s;
    Part  p = makePart(Is::Pi5);
    p.name = "PI1", p.text = "print(1)";
    std::string every;
    for (int k = 0; k < 256; ++k) every += static_cast<char>(k);
    p.files.put("every byte.bin", every + every), p.files.put("empty", ""), p.files.put("a \"quoted\" \\ name\t\xC3\xA9", "line\nline\r\n");
    s.add(p);
    Sheet       t;
    std::string e;
    if (!t.load(s.save(), e) || t.parts.size() != 1 || t.parts[0].files != s.parts[0].files || t.save() != s.save()) bad += " a circuit does not keep its files: " + e;
    result(bad.empty(), "What programs have written stays, and files are saved with the circuit", bad);

    // A mistake is told where it was made, whatever it passes on its way out.
    const std::string helper = "LOTS = 3\ndef twice(x):\n    return LOTS * y\n", held = "import helper\nclass Held:\n    def __enter__(self):\n        return self\n    def __exit__(self, *a):\n        print('out', a[0].__name__)\n";
    struct Place {
        const char *program, *prints, *told;
        int         line;  // of the program; 0: it is in a module
    };
    static const Place kPlaces[] = {
        {"try:\n    with Held():\n        helper.twice(2)\nfinally:\n    print('last')\n", "out NameError\nlast\n", "helper.py, line 3: NameError: name 'y' is not defined", 0},
        {"def f():\n    try:\n        with Held():\n            [][3]\n    except ValueError:\n        pass\nf()\n", "out IndexError\n", "IndexError: list index out of range", 10},
        {"try:\n    try:\n        1 / 0\n    except ZeroDivisionError as e:\n        raise RuntimeError('second') from e\nfinally:\n    print('last')\n", "last\n", "RuntimeError: second", 11},
        {"try:\n    1 / 0\nexcept ZeroDivisionError as e:\n    kept = e\nprint('between')\nwith Held():\n    raise kept\n", "between\nout ZeroDivisionError\n", "ZeroDivisionError: division by zero", 8}};
    bad.clear();
    for (const Place& w : kPlaces) {
        const std::string text = held + w.program;
        const Ran         ran  = runsWith({"places", Language::Python, {{"main.py", text.c_str()}, {"helper.py", helper.c_str()}}, ""}, 1.0);
        if (ran.mistake != w.told || ran.line != w.line || ran.printed.compare(0, std::strlen(w.prints), w.prints) != 0) bad += " '" + ran.mistake + say("' in line %d instead of %d of '", ran.line, w.line) + w.program + "', after '" + ran.printed + "';";
    }
    result(bad.empty(), "Mistakes are told where they were made", bad.empty() ? "in a module and in the program, after they have passed 'with', 'except' and 'finally'" : bad.substr(1));
}

// ---- What belongs to a Raspberry Pi -----------------------------------------------------------------------------------------------------
void testZero() {
    const char* const kProgram = R"_(from gpiozero import LEDBoard, LEDBarGraph, TrafficLights, Robot, PhaseEnableMotor, PWMLED, LED, Button, ButtonBoard, CPUTemperature, TimeOfDay, DiskUsage, LoadAverage, LEDCharDisplay, Device
from gpiozero.pins.pigpio import PiGPIOFactory
from gpiozero.tools import negated, scaled, sin_values, any_values, clamped, zip_values, ramping_values, alternating_values, smoothed
import gpiozero
from datetime import time as clock
from itertools import islice
from time import sleep
Device.pin_factory = PiGPIOFactory(host="192.168.1.3")
b = LEDBoard(2, 3, (4, 5), pwm=True, power=6)
print(len(b), b.value, len(b.leds), b.power.value)
b.on(); print(b.value)
b.off(0, 1); print(b.value, b[2].value)
b.value = (0.5, 0.25, (1, 0), 0.125); print(b.value, b.is_active)
b.close()
g = LEDBarGraph(2, 3, 4, 5, pwm=False)
g.value = 0.5; print([l.value for l in g], g.value, g.lit_count)
g.value = -0.25; print([l.value for l in g], g.value, g.lit_count)
g.lit_count = 3; print([l.value for l in g], g.value)
g.close()
g = LEDBarGraph(2, 3, 4, 5, pwm=True); g.value = 0.6; print([round(l.value, 3) for l in g], round(g.value, 3)); g.close()
t = TrafficLights(9, 10, 11)
t.amber.on(); print(t.value, t.red.is_lit, t.amber.is_lit, t.yellow.is_lit); t.off(); t.close()
r = Robot(left=(4, 14), right=(17, 18))
r.forward(0.5); print(r.value); r.left(); print(r.value); r.reverse(); print(r.value); r.stop(); print(r.value); r.forward(curve_left=0.5); print(r.value); r.close()
m = PhaseEnableMotor(12, 5); m.backward(0.3); print(m.value); m.forward(); print(m.value); m.reverse(); print(m.value); m.close()
led = PWMLED(17); led.source_delay = 0.02
led.source = scaled(sin_values(50), 0, 1, -1, 1)
sleep(0.251); a = led.value; sleep(0.5); print("fed", round(a, 3), round(led.value, 3)); led.source = None; v = led.value; sleep(0.1); print(led.value == v)
other = LED(18); btn = Button(23)
other.source = negated(btn); sleep(0.05); print("negated", other.value, list(islice(btn.values, 3)))
other.source = btn; sleep(0.05); print("same", other.value)
print([round(x, 2) for x in islice(ramping_values(8), 10)], list(islice(alternating_values(), 4)), list(islice(zip_values(led, other), 2)), list(islice(any_values(led, other), 2)))
c = CPUTemperature(min_temp=50, max_temp=90); print(40 < c.temperature < 60, c.is_active)
print(TimeOfDay(clock(7), clock(23)).is_active, TimeOfDay(clock(23), clock(7)).is_active, DiskUsage().usage, LoadAverage().load_average)
d = LEDCharDisplay(2, 3, 4, 5, 6, 7, 8, dp=9); d.value = "7."; print([l.value for l in d.leds], d.value); d.close()
try: LED(17)
except gpiozero.GPIOPinInUse as e: print("in use:", e)
bb = ButtonBoard(20, 21, up=26); print(bb.value, bb.is_pressed, bb.up.is_pressed)
print(sorted(n for n in dir(gpiozero) if n[0].isupper())[:12])
lb = LEDBoard(2, 3, 4); lb.blink(0.1, 0.1, n=2); sleep(0.05); print(lb.value); sleep(0.1); print(lb.value); sleep(0.5); print(lb.value)
)_";
    const char* const kPrints = R"_(4 LEDBoardValue(device_0=0.0, device_1=0.0, device_2=LEDBoardValue(device_0=0.0, device_1=0.0), power=0.0) 5 0.0
LEDBoardValue(device_0=1.0, device_1=1.0, device_2=LEDBoardValue(device_0=1.0, device_1=1.0), power=1.0)
LEDBoardValue(device_0=0.0, device_1=0.0, device_2=LEDBoardValue(device_0=1.0, device_1=1.0), power=1.0) LEDBoardValue(device_0=1.0, device_1=1.0)
LEDBoardValue(device_0=0.5, device_1=0.25, device_2=LEDBoardValue(device_0=1.0, device_1=0.0), power=0.125) True
[1, 1, 0, 0] 0.5 2
[0, 0, 0, 1] -0.25 -1
[1, 1, 1, 0] 0.75
[1.0, 1.0, 0.4, 0.0] 0.6
TrafficLightsValue(red=0, amber=1, green=0) False True True
RobotValue(left_motor=0.5, right_motor=0.5)
RobotValue(left_motor=-1.0, right_motor=1.0)
RobotValue(left_motor=1.0, right_motor=-1.0)
RobotValue(left_motor=0.0, right_motor=0.0)
RobotValue(left_motor=0.5, right_motor=1.0)
-0.3
1.0
-1.0
fed 0.999 0.001
True
negated 1 [0, 0, 0]
same 0
[0, 0.25, 0.5, 0.75, 1.0, 1.0, 0.75, 0.5, 0.25, 0.0] [False, True, False, True] [(0.0009866357858642205, 0), (0.0009866357858642205, 0)] [True, True]
True False
True False 18.6 0.25
[1, 1, 1, 0, 0, 0, 0, 1] 7.
in use: pin GPIO17 is already in use by the PWMLED
ButtonBoardValue(device_0=0, device_1=0, up=0) False False
['AngularServo', 'BadPinFactory', 'Button', 'ButtonBoard', 'Buzzer', 'CPUTemperature', 'CompositeDevice', 'CompositeDeviceError', 'CompositeOutputDevice', 'Device', 'DeviceClosed', 'DigitalInputDevice']
LEDBoardValue(device_0=1, device_1=1, device_2=1)
LEDBoardValue(device_0=0, device_1=0, device_2=0)
LEDBoardValue(device_0=0, device_1=0, device_2=0)
(the program has ended: gpiozero lets go of its pins)
)_";
    struct Quiet : NoPins {  // (nobody presses a button)
        bool   level(int, double) override { return true; }
        double edge(int, bool, double, double) override { return kNever; }
    } pins;
    const Ran r = runs(kProgram, Language::Python, 10.0, pins);
    result(r.mistake.empty() && apart(r.printed, kPrints).empty(), "gpiozero's boards, robots, tools and sources of values", apart(r.printed, kPrints) + " " + r.mistake);
}
void testLinux() {
    BusRig r = rigOf(kPi, R"_(import os, glob, time, subprocess, pathlib
device_file = glob.glob('/sys/bus/w1/devices/' + '28*')[0] + '/w1_slave'
def read_temp_raw():
    f = open(device_file, 'r')
    lines = f.readlines()
    f.close()
    return lines
def read_temp():
    lines = read_temp_raw()
    while lines[0].strip()[-3:] != 'YES':
        time.sleep(0.2)
        lines = read_temp_raw()
    equals_pos = lines[1].find('t=')
    if equals_pos != -1:
        return float(lines[1][equals_pos+2:]) / 1000.0
t0 = time.monotonic()
print(device_file, read_temp(), round(time.monotonic() - t0, 2))
print(read_temp_raw()[0], end="")
print(os.path.exists("/sys/bus/w1/devices"), os.path.exists("/nothing"), os.listdir("/sys/bus/w1/devices")[-1])
print(pathlib.Path("/sys/class/thermal/thermal_zone0/temp").read_text().strip(), open("/proc/device-tree/model").read().strip("\0"))
print(subprocess.check_output(["vcgencmd", "measure_temp"]).decode(), end="")
while not subprocess.check_output("hostname -I", shell=True).strip(): time.sleep(0.2)  # (it is still joining the network)
print(subprocess.check_output("hostname -I | cut -d' ' -f1", shell=True).decode("utf-8"), end="")
print(subprocess.check_output("ip -4 addr show wlan0 | grep 'inet ' | awk '{print $2}'", shell=True, text=True), os.popen("iwgetid -r").read(), sep="", end="")
print(subprocess.run(["ping", "-c", "2", "192.168.1.1"], capture_output=True, text=True).stdout.splitlines()[-2], os.system("ping -c 1 -W 0.5 192.168.1.99 > /dev/null"))
print(subprocess.run("top -bn1 | grep load | awk '{printf \"CPU Load: %.2f\", $(NF-2)}'", shell=True, capture_output=True, text=True).stdout)
print(os.popen("hostname").read(), end="")
print(os.system("uname -r"))
try: open("/sys/nothing")
except FileNotFoundError as e: print("no:", e)
try: open("nothing.txt")
except FileNotFoundError as e: print("no:", e)
with open("own.txt", "w") as f: f.write("own")
print(open("own.txt").read(), glob.glob("*.txt"))
for k in range(5): print("\r%d %%" % (25 * k), end=""); time.sleep(0.1)
print()
os.system("sudo shutdown -h now")
print("not reached")
)_");
    kit(r, Is::Dallas, "U1", {{"celsius", 21.5}});
    r.part(Is::Router, "NET1", {});
    Live l;
    l.window(0.05), l.update(r.done());
    while (l.time() < 12.0 && l.error().empty() && !l.computer(0)->program().over()) l.run(0.05, kPatience);
    // (How warm the processor is, and how much it has to do, is left out.)
    std::string said = printedBy(l), bad = l.error();
    const char* const kLines[] = {"/w1_slave 21.5 0.7", " YES\n", "True False ", "Raspberry Pi 4 Model B", "temp=4", "'C\n192.168.1.", "\n192.168.1.", "/24\nLab\n2 packets transmitted, 2 received, 0% packet loss, time 100", "ms 256\nCPU Load: ", "raspberrypi\n6.", "\n0\nno: [Errno 2] No such file or directory: '/sys/nothing'\nno: [Errno 2] No such file or directory: 'nothing.txt'\nown ['own.txt']\n",
                                  "\r100 %\n"};
    size_t at = 0;
    for (const char* w : kLines) {
        const size_t k = said.find(w, at);
        if (k == std::string::npos) bad += std::string(" '") + w + "' is missing;";
        else at = k + std::strlen(w);
    }
    if (said.find("not reached") != std::string::npos || !l.computer(0)->program().over()) bad += " it goes on after its shutdown;";
    result(bad.empty(), "A Raspberry Pi has Linux's files and commands", bad.empty() ? "a DS18B20 under /sys/bus/w1/devices, vcgencmd, hostname, top, shutdown ..." : bad + " It said: " + said);
}

// What a terminal shows of what a program prints.
void testTerminal() {
    static const struct {
        const char*    prints;
        const char32_t* shows;
    } kRows[] = {
        {"plain\\ntext", U"plain\ntext"}, {"10 %\\r100 %", U"100 %"}, {"long line\\rshort", U"shortline"}, {"\\rone\\ntwo\\rT", U"one\nTwo"}, {"ab\\b\\bX", U"Xb"}, {"a\\tb", U"a       b"},
        {"old\\r\\x1b[Knew", U"new"}, {"one\\ntwo\\x1b[A!", U"one!\ntwo"}, {"gone\\x1b[2J\\x1b[Hhere", U"here"}, {"\\x1b[31mred\\x1b[0m", U"red"}, {"\\u00e9\\u20ac\\r\\u00e8", U"\u00e8\u20ac"}, {"12345\\x1b[2D__", U"123__"},
    };
    std::string bad;
    for (const auto& row : kRows) {
        NoPins      pins;
        Program     p;
        ScriptError e;
        pins.t1 = 1.0;
        if (!p.load(std::string("print('") + row.prints + "', end='')\nwhile True: pass\n", Language::Python, pins, Pace(), e)) bad += " " + e.text;
        p.start(0.0), p.run(1e-3);
        std::u32string shows = p.screen();
        while (!shows.empty() && (shows.back() == U'\n' || shows.back() == U' ')) shows.pop_back();
        if (shows != row.shows) bad += std::string(" ") + row.prints + ";";
    }
    result(bad.empty(), "The console shows what a terminal shows", bad.empty() ? say("%d texts with \\r, \\b, tabs and codes", static_cast<int>(std::size(kRows))) : "wrong:" + bad);
}

// ---- The converter MCP3008 ----------------------------------------------------------------------------------------------------------------
// Whole bytes in one go give the same numbers as edge by edge.
void testQuickConverter() {
    static const char* const kPrograms[3] = {
        "from gpiozero import MCP3008\nfrom time import sleep\na, b, d = MCP3008(channel=0), MCP3008(channel=5), MCP3008(channel=0, differential=True)\nfor k in range(12):\n    print(a.raw_value, b.raw_value, d.raw_value)\n    sleep(0.0031)\n",
        "from machine import Pin, SPI\nimport time\nspi = SPI(0, baudrate=1000000, sck=Pin(18), mosi=Pin(19), miso=Pin(16))\ncs = Pin(17, Pin.OUT, value=1)\ndef read(ch, alone=8):\n    b = bytearray(3)\n    cs(0)\n    spi.write_readinto(bytes((1, (alone + ch) << 4, 0)), b)\n    cs(1)\n    return (b[1] & 3) << 8 | b[2]\n"
        "for k in range(12):\n    print(read(0), read(5), read(0, 0))\n    time.sleep_us(3100)\n",
        "#include <SPI.h>\nint got(int ch, int alone) {\n  digitalWrite(10, LOW);\n  SPI.transfer(1);\n  byte b = SPI.transfer((alone + ch) << 4), c = SPI.transfer(0);\n  digitalWrite(10, HIGH);\n  return (b & 3) << 8 | c;\n}\n"
        "void setup() {\n  Serial.begin(115200); pinMode(10, OUTPUT); digitalWrite(10, HIGH); SPI.begin();\n  SPI.beginTransaction(SPISettings(1000000, MSBFIRST, SPI_MODE0));\n"
        "  for (int k = 0; k < 12; k++) {\n    int a = got(0, 8), b = got(5, 8), d = got(0, 0);\n    Serial.print(a); Serial.print(' '); Serial.print(b); Serial.print(' '); Serial.println(d);\n    delayMicroseconds(3100);\n  }\n}\nvoid loop() {}\n",
    };
    std::string bad;
    long long   steps[2] = {};
    double      most = 0.0;
    for (int family = 0; family < 3; ++family) {
        BusRig r = rigOf(static_cast<Family>(family), kPrograms[family]);
        r.part(Is::Adc, "U1").join("U1.VDD", "VDD").join("U1.VREF", "VDD").join("U1.AGND", "GND").join("U1.DGND", "GND").join("U1.CLK", "CLK").join("U1.DIN", "MOSI").join("U1.DOUT", "MISO").join("U1.CS", "CS");
        r.part(Is::Sine, "V1", {{"volts", 1.0}, {"hertz", 50.0}, {"offset", 1.65}}).join("V1.+", "WAVE").join("V1.-", "GND").join("U1.CH0", "WAVE");
        r.part(Is::Supply, "V2", {{"volts", 1.2}}).join("V2.+", "STEADY").join("V2.-", "GND").join("U1.CH5", "STEADY").join("U1.CH1", "STEADY");
        Sheet               s = r.done();
        std::vector<double> got[2];
        for (int slow : {0, 1}) {
            partOf(s, "PC1").put("buses", slow);
            Live l;
            l.window(0.05), l.update(s), l.window(0.05);
            while (l.time() < 0.6 && l.error().empty() && numbersIn(printedBy(l)).size() < 36) l.run(0.005, kPatience);
            got[slow] = numbersIn(printedBy(l)), steps[slow] += l.engine()->steps();
            if (got[slow].size() < 36) bad += say(" %d: only %d numbers;", family, static_cast<int>(got[slow].size()));
        }
        const double rail = family == 2 ? 5.0 : 3.3;
        for (size_t k = 0; k < std::min<size_t>({36, got[0].size(), got[1].size()}); ++k) {
            // (The wave moves by 0.31 V in a millisecond; what goes before a reading may take a little longer edge by edge.)
            const double off = std::fabs(got[0][k] - got[1][k]);
            most = std::max(most, off);
            if (off > (k % 3 == 1 ? 1.0 : 6.0)) bad += say(" %d: %g instead of %g;", family, got[0][k], got[1][k]);
            if (k % 3 == 1 && std::fabs(got[0][k] - 1024.0 * 1.2 / rail) > 1.5) bad += say(" %d: 1.2 V are %g;", family, got[0][k]);
            // Between two inputs: what is left when the other one is taken away, and never less than nothing.
            if (k % 3 == 2 && std::fabs(got[0][k] - std::max(0.0, got[0][k - 2] - got[0][k - 1])) > 40.0) bad += say(" %d: the difference is %g, not %g;", family, got[0][k], got[0][k - 2] - got[0][k - 1]);
        }
    }
    result(bad.empty() && 2 * steps[0] < steps[1], "A converter is read in one go", bad.empty() ? say("3 programs measure the same as edge by edge, within %g of 1024, with %lld steps instead of %lld", most, steps[0], steps[1]) : bad);
}

// ---- A program that runs outside the lab ---------------------------------------------------------------------------------------------
// A Python that is played: what each of its threads computes and says is written down, and time outside goes on only while the lab
// waits for it. (Whether a real one gets on with the lab is a matter for app_tests.cpp.)
struct Played : Link {
    enum What { Hello, Call, Get, Set, Import, Help, Print, Begin, Lives, End, Wait, Wake, Done, Over, Gone, Knows, Stopped, Nets };
    using Things = std::vector<int>;  // the numbers of what it has got from the lab so far
    struct Act {
        double works = 0.0;  // s outside: so long it computes first,
        double halts = 0.0;  // then for so long it does not:
        bool   held  = false;  // because this computer has no time for it, or because it waits for something that is not the lab's.
        What   what  = Print;  // Then it says this,
        std::function<std::string(const Things&)> more;  // with that.
    };
    struct Thread {
        int              id = 0;
        std::vector<Act> acts;
        size_t           next   = 0;
        double           begins = 0.0;               // the time outside when it came to its next act
        double           used   = 0.0;               // s that it has computed before
        double           base   = 0.0, mark = 0.0;   // the circuit's time in the answer that it got last, and how much it had computed then
        bool             lives  = false, waits = false;
        std::string      answers;                    // T and F, one after the other: a value that is true, or not
        double at() const { return base + (used - mark) * kSlow; }
    };
    static constexpr double kCycles = 1e9, kCall = 100.0, kSlow = 2.0;  // cycles in a second, and for a call; so many times as long takes everything on the board
    std::deque<Thread> threads;
    Things             things;
    double             t = 0.0;
    int                spoils = -1, said = 0;   // which message is damaged
    std::mt19937*      dice = nullptr;
    bool               dies = false;            // after its last act the process is gone
    std::vector<std::pair<int, std::string>>* log = nullptr;  // who got which answers

    // Values as Python's module marshal writes them.
    static std::string four(int n) {
        std::string s;
        for (int k = 0; k < 4; ++k) s += static_cast<char>(static_cast<unsigned>(n) >> (8 * k) & 255u);
        return s;
    }
    static std::string whole(int n) { return "i" + four(n); }
    static std::string real(double x) {
        char b[8];
        std::memcpy(b, &x, 8);
        return "g" + std::string(b, 8);
    }
    static std::string text(const std::string& s) { return "u" + four(static_cast<int>(s.size())) + s; }
    static std::string row(const std::vector<std::string>& of) {
        std::string s = "(" + four(static_cast<int>(of.size()));
        for (const std::string& x : of) s += x;
        return s;
    }
    static std::string thing(int number) { return row({".", whole(0), whole(number)}); }

    ~Played() override {
        if (!log) return;
        for (const Thread& x : threads) log->push_back({x.id, x.answers});
    }
    double now() override { return t; }
    void   wait(double seconds) override { t += std::max(seconds, 1e-6); }  // (a clock never stands still)
    std::string loose() override { return ""; }
    bool   gone() override { return dies && std::all_of(threads.begin(), threads.end(), [](const Thread& x) { return x.next == x.acts.size(); }); }
    std::uint64_t spent(long long number) override {
        double all = 0.0;
        for (const Thread& x : threads)
            if (number == 0 || number == 100 + x.id) all += x.used + (x.lives && !x.waits && x.next < x.acts.size() ? std::clamp(t - x.begins, 0.0, x.acts[x.next].works) : 0.0);
        return 1000u + static_cast<std::uint64_t>(all * kCycles);
    }
    bool rests(long long number) override {
        for (const Thread& x : threads)
            if (number == 100 + x.id && x.lives && !x.waits && x.next < x.acts.size()) return !x.acts[x.next].held;
        return true;
    }
    bool next(std::string& message) override {
        for (Thread& x : threads) {
            if (!x.lives || x.waits || x.next >= x.acts.size()) continue;
            const Act&   a    = x.acts[x.next];
            const double ends = x.begins + a.works + a.halts;
            if (t < ends) continue;
            x.used += a.works, x.begins = ends, ++x.next;
            const std::string more = a.more ? a.more(things) : "";
            // (A row of values, whose number stands in front.)
            int many = 5;
            for (size_t k = 0; k < more.size(); ++many) k = after(more, k);
            message = "(" + four(many) + whole(a.what) + whole(x.id) + real(a.what == Hello ? 0.0 : x.at()) + real(1000.0 + x.used * kCycles) + whole(static_cast<int>(x.next)) + more;
            x.waits = a.what <= Help || a.what == Wait;
            if (a.what == Begin)
                for (Thread& y : threads)
                    if (more == whole(y.id)) y.lives = true, y.begins = t, y.base = x.at();
            if (said++ == spoils)
                for (int k = 0, n = 1 + static_cast<int>((*dice)() % 3); k < n; ++k) message[(*dice)() % message.size()] = static_cast<char>((*dice)() & 255);
            return true;
        }
        return false;
    }
    static size_t after(const std::string& s, size_t k) {  // where the next value begins
        const auto count = [&] { return static_cast<size_t>(static_cast<unsigned char>(s[k + 1])) | static_cast<size_t>(static_cast<unsigned char>(s[k + 2])) << 8; };
        switch (s[k]) {
            case 'i': return k + 5;
            case 'g': return k + 9;
            case 'u': case 's': return k + 5 + count();
            case '(': {
                size_t       at = k + 5;
                const size_t n  = count();
                for (size_t j = 0; j < n; ++j) at = after(s, at);
                return at;
            }
            default: return k + 1;
        }
    }
    // (strand, it went well, time, plain, value, changes)
    void send(const std::string& m, bool event) override {
        if (event || m.size() < 22 || m[0] != '(') return;
        int id = 0, number = 0;
        std::memcpy(&id, m.data() + 6, 4);
        for (Thread& x : threads) {
            if (x.id != id) continue;
            std::memcpy(&x.base, m.data() + 12, 8);
            x.waits = false, x.begins = t, x.mark = x.used;
            x.answers += m[10] == 'F' ? 'x' : m[21] == 'T' || m[21] == 'F' ? m[21] : '.';
            if (m.size() > 37 && m[21] == '(' && m[26] == '.' && m[27] == 'i' && m[28] == 0 && m[32] == 'i') std::memcpy(&number, m.data() + 33, 4), things.push_back(number);
        }
    }
};
// A pin gets the name of a net.
void call(Draft& d, const char* pin, const char* net) {
    Spot at;
    if (!d.sheet.pinAt(pin, at)) d.trouble += std::string(" There is no pin ") + pin + ".";
    else if (std::strcmp(net, "GND") == 0) d.ground(at.x, at.y);
    else d.label(net, at.x, at.y);
}
struct PlayedDoors : Outdoors {
    std::function<std::unique_ptr<Link>()> opens;
    bool may(const std::string&, const Files&, std::string&) override { return true; }
    std::unique_ptr<Link> open(int, const std::string&, const Files&, const Abode&) override { return opens(); }
};
// It blinks, waits for something of this computer's, is held up by it, and has a second thread that waits for the first one.
std::unique_ptr<Played> playedBlinker() {
    using P = Played;
    const auto call = [](size_t what, const char* name, const std::string& with) {
        return [=](const P::Things& things) { return P::thing(what < things.size() ? things[what] : 0) + (name ? P::text(name) : "N") + with + "N"; };
    };
    const auto just  = [](const std::string& s) { return [s](const P::Things&) { return s; }; };
    const auto sleep = [&](double s) { return P::Act{0.0, 0.0, false, P::Help, just(P::text("_sleep") + P::row({P::real(s)}))}; };
    const std::string none = P::row({});
    auto p = std::make_unique<P>();
    P::Thread main, other;
    main.lives = true;
    main.acts  = {
        {0.3, 0.0, false, P::Hello, just(P::text("3.11") + P::real(P::kCall) + P::whole(100) + "F")},
        {0.0, 0.0, false, P::Import, just(P::text("gpiozero"))},
        {0.0, 0.0, false, P::Get, [](const P::Things& t) { return P::thing(t.empty() ? 0 : t[0]) + P::text("LED"); }},
        {0.0, 0.0, false, P::Call, call(1, nullptr, P::row({P::whole(17)}))},
        {0.002, 0.0, false, P::Call, call(2, "on", none)},     // it has computed for 4 ms of the board's time
        sleep(0.1),
        {0.0, 0.0, false, P::Call, call(2, "off", none)},
        {0.0, 0.02, false, P::Call, call(2, "on", none)},      // it had to wait for something: about as long in the circuit
        sleep(0.05),
        {0.001, 0.03, true, P::Call, call(2, "off", none)},    // it was not let run: that does not count
        {0.0, 0.0, false, P::Begin, just(P::whole(7))},
        {0.0, 0.0, false, P::Wait, just(P::real(0.2))},        // nobody wakes it
        {0.0, 0.0, false, P::Wake, just(P::whole(7))},
        {0.0, 0.0, false, P::Wait, just("N")},                 // the other one does
        {0.0, 0.0, false, P::Print, just(P::text("said\n"))},
        {0.0, 0.0, false, P::Over, just(P::text("") + P::whole(0) + P::text(""))},
    };
    other.id   = 7;
    other.acts = {
        {0.0, 0.0, false, P::Lives, just(P::whole(107))},
        {0.0, 0.0, false, P::Wait, just("N")},
        {0.0, 0.0, false, P::Call, call(2, "toggle", none)},
        {0.0, 0.0, false, P::Wake, just(P::whole(0))},
        {0.0, 0.0, false, P::End, nullptr},
    };
    p->threads = {main, other};
    return p;
}
struct PlayedRun {
    NoPins                  pins;
    PlayedDoors             doors;
    std::unique_ptr<ckt::Runner> r;
    int                     pictures = 0;
    explicit PlayedRun(std::function<std::unique_ptr<Link>()> opens) {
        doors.opens = std::move(opens);
        Abode like;
        like.call = Played::kSlow * Played::kCall / Played::kCycles;
        r = makeOutside("", Files(), pins, Pace(), like, doors, 1);
        r->start(0.0);
    }
    void go(double seconds, int most) {
        for (double at = 0.0; at < seconds && !r->ended() && pictures < most;) {
            pins.t1 = at + 1e-3;
            r->begins(0.01), ++pictures;
            int guard = 0;
            do r->run(pins.t1);
            while (r->clock() < pins.t1 - 1e-9 && !r->behind() && ++guard < 1000);
            if (r->clock() >= pins.t1 - 1e-9) at += 1e-3;
        }
    }
};
void testOutside() {
    std::string bad;
    std::vector<std::pair<int, std::string>> log;
    {
        PlayedRun p([&log] { auto l = playedBlinker(); l->log = &log; return l; });
        p.go(2.0, 20000);
        if (!p.r->ended() || !p.r->wrong().text.empty()) bad += " it does not come to its end: " + p.r->wrong().text + ";";
        if (p.r->said() != "said\n(the program has ended: gpiozero lets go of its pins)\n") bad += " it said '" + p.r->said() + "';";
        const auto& did = p.pins.did;
        std::string seen;
        for (const auto& [at, what] : did) seen += say(" %s %.4f", what.c_str(), at);
        // on for 0.1 s; off for about 20 ms, and never less; on for 0.05 s and what it computed; off until the other thread turns it over.
        static const struct { const char* what; double least, most; } kSteps[] = {{"17-", 0.0, 0.0005}, {"17+", 0.004, 0.0042}, {"17-", 0.1, 0.1002}, {"17+", 0.02, 0.045}, {"17-", 0.052, 0.0522}, {"17+", 0.2, 0.2003}};
        double last = 0.0;
        if (did.size() < std::size(kSteps)) bad += " too little happens:" + seen + ";";
        else
            for (size_t k = 0; k < std::size(kSteps); last = did[k++].first)
                if (did[k].second != kSteps[k].what || did[k].first - last < kSteps[k].least - 1e-6 || did[k].first - last > kSteps[k].most) bad += say(" step %d is %s after %.5f s;", static_cast<int>(k), did[k].second.c_str(), did[k].first - last);
        p.r.reset();
        // Which waits ended because of the time (F), and which because somebody else woke them (T)?
        if (log.size() != 2 || log[0].second.find_first_not_of('.') == std::string::npos || log[0].second.substr(log[0].second.find_first_not_of('.')) != "FT" || log[1].second != "T.") bad += " the threads got '" + (log.size() == 2 ? log[0].second + "' and '" + log[1].second : "nothing") + "';";
    }
    // Nobody there, somebody who goes without a word, and somebody who does not make sense.
    {
        PlayedRun p([] { return std::unique_ptr<Link>(); });
        if (p.r->wrong().text != "this computer's Python could not be started") bad += " not started: '" + p.r->wrong().text + "';";
        PlayedRun q([] { return std::make_unique<Played>(); });
        q.go(1.0, 1000000);
        if (q.r->wrong().text != "this computer's Python does not answer") bad += " silent: '" + q.r->wrong().text + "';";
        PlayedRun s([] {
            auto l = playedBlinker();
            l->threads.pop_back(), l->threads[0].acts.resize(6), l->dies = true;
            return l;
        });
        s.go(1.0, 100000);
        if (s.r->wrong().text != "its Python has ended without a word") bad += " gone: '" + s.r->wrong().text + "';";
    }
    std::mt19937 dice(11);
    int          senseless = 0;
    for (int k = 0; k < 240; ++k) {
        PlayedRun p([&] { auto l = playedBlinker(); l->dice = &dice, l->spoils = k % 20; return l; });
        p.go(1.0, 600);
        senseless += p.r->wrong().text.find("makes no sense") != std::string::npos;
    }
    if (senseless < 24) bad += say(" only %d of 240 damaged messages are noticed;", senseless);

    // A neural network that it computes itself: the lab is told what goes in, and works it out once more for those who look.
    for (const bool wrong : {false, true}) {
        using P = Played;
        std::string one(784, '\x80');
        for (size_t y = 4; y < 24; ++y) one[28 * y + 13] = one[28 * y + 14] = '\x7F';
        const auto bytes = [](const std::string& s) { return "s" + P::four(static_cast<int>(s.size())) + s; };
        const auto tells = [&](const std::string& model, int runs) {
            const std::string shape = P::row({P::whole(1), P::whole(28), P::whole(wrong ? 27 : 28), P::whole(1)}), in = P::row({P::text("x"), P::text("int8"), shape, bytes(one)});
            const std::string all   = P::row({P::row({P::whole(5), P::text("digits.tflite"), model, P::whole(runs), P::real(0.01), P::real(2e-4), P::row({in})})}) + P::row({P::whole(4)});
            return P::Act{0.0, 0.0, false, P::Nets, [all](const P::Things&) { return all; }};
        };
        const std::string file = modelNamed("digits.tflite");
        PlayedRun p([&] {
            auto l = playedBlinker();
            std::vector<P::Act>& acts = l->threads[0].acts;
            acts = {acts[0], tells(bytes(file), 1), tells("N", 7), acts.back()}, l->threads.resize(1);
            return l;
        });
        p.go(1.0, 100000);
        if (wrong) {
            if (p.r->wrong().text.find("makes no sense") == std::string::npos) bad += " a picture of the wrong size goes into a network;";
            continue;
        }
        const auto minds = p.r->minds();
        if (minds.size() != 1 || minds[0]->name != "digits.tflite" || minds[0]->runs != 7 || !minds[0]->apart || minds[0]->in.size() != 1) {
            bad += " the lab does not see its network: " + p.r->wrong().text + ";";
            continue;
        }
        ckt::Run run;
        run.in = minds[0]->in;
        minds[0]->net->run(run);
        const signed char* const y = run.out.at(0).as<signed char>();
        if (std::max_element(y, y + 10) - y != 1) bad += " it reads something else than a one;";
    }

    // This computer never has time for it when it is its turn. The circuit has to wait for it right where it is: its pulses are
    // all as long as each other, and another board measures them.
    {
        PlayedDoors doors;
        doors.opens = [] {
            using P = Played;
            auto       p    = playedBlinker();
            const auto late = [](P::Act a) { return a.halts = 0.005, a.held = true, a; };
            std::vector<P::Act>& acts = p->threads[0].acts;
            const P::Act on = acts[7], off = acts[6], over = acts.back();
            acts.resize(4), p->threads.resize(1);
            const auto sleep = [](double s) { return P::Act{0.0, 0.0, false, P::Help, [s](const P::Things&) { return P::text("_sleep") + P::row({P::real(s)}); }}; };
            for (int k = 0; k < 15; ++k)
                for (const P::Act& a : {sleep(1e-3 + 1e-5 * k), late(on), sleep(5e-5), late(off)}) acts.push_back(a);
            acts.push_back(over);
            return p;
        };
        Draft d("", "");
        d.put(Is::Pi4, "PI1", 0, 0).put("chip", 1.0);
        d.put(Is::Pico, "PI2", 60, 0).text = "from machine import Pin, time_pulse_us\np = Pin(15, Pin.IN)\nprint(*[time_pulse_us(p, 1, 3000000) for k in range(15)])\n";
        call(d, "PI1.GPIO17", "A"), call(d, "PI2.GP15", "A"), call(d, "PI1.GND", "GND"), call(d, "PI2.GND", "GND");
        Live l;
        l.doors = &doors, l.window(2.0), l.update(d.done());
        for (int k = 0; k < 3000 && l.time() < 1.0; ++k) l.run(1.0 / 60.0, 10.0);
        const std::string        told = l.computer(l.sheet().named("PI2"))->program().printed();
        std::istringstream       in(told);
        std::vector<int>         wide;
        for (int us; in >> us;) wide.push_back(us);
        if (wide.size() != 15 || *std::max_element(wide.begin(), wide.end()) - *std::min_element(wide.begin(), wide.end()) > 1) bad += " its pulses, in microseconds: " + told + l.error() + d.trouble + ";";
    }
    result(bad.empty(), "A program outside the lab keeps the circuit's time", bad.empty() ? say("computing, sleeping, waiting, held up, two threads; 240 damaged messages, %d of them senseless", senseless) : bad);
}

}  // namespace
