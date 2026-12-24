#!/usr/bin/env python3
"""Make model_draw.inc at build time, on the player's machine, from their own recompiler output.

model_draw.inc is the game's static-model draw (campaign 0x82429478, cod3mp 0x82440358) with everything it calls,
the cell callback it hands nglListAddMesh (0x8241FCE8 / 0x82437C78) and every material class's AddNode the list
submit can call through a vtable. It is transcribed from the recompiler's generated C++ (the code the game runs) for
the native world pass (world_pass.cpp, model_draw.cpp: the static models of the cells at a wide picture's sides).
Guest memory is routed through model_draw.h's DrawMemory, so the transcription never writes guest memory: its writes
go to the port's own lines (the stack, the scene's list heads, the model's lighting record, the game's scratch
globals) or into the world pass's host window (the nodes, objects, light sets and state blocks the frame allocator
hands out, which the port points at that window). Nothing is rewritten: the arithmetic, the flush-mode switches and
the branch structure are the generated code's, line for line; the save/restore helpers are transcribed too, so every
caller keeps its registers as in the game. The file is made from the player's disc, like the rest of
recomp/generated, so it is never committed or published: the build makes it into its own folder
(recomp/CMakeLists.txt, mp/CMakeLists.txt), and only this script ships. After tools/gen_pass_fill.py.

  gen_model_draw.py --program campaign --generated <recomp>/generated/default --out <build>/model_draw/model_draw.inc
  gen_model_draw.py --program cod3mp   --generated <recomp>/mp/generated/codmp --out <build>/model_draw/model_draw.inc

An indirect call (bctrl) goes to Md_Indirect: a switch over every transcribed function with an address; any other
target ends the model's draw through DrawMemory::Unknown (counted by address in the world pass's log, and the
model's writes are rolled back). Functions are found through the recompiler's address table (<program>_init.cpp), so a
name the symbol maps give a function (nglListAddMesh, nullsub) changes nothing; pins are kept by address.

Each function is checked before anything is written: its instruction count and a SHA-256 of its instruction listing
(the generated code's "// mnemonic operands" lines: the game's code) and of its transcription must be the ones pinned
in EXPECTED. A missing input, a function not found, a mismatch or a line the transcription can't route refuses the
whole file with a message saying which and why; no partial file is ever left. The same inputs give the same bytes.

  gen_model_draw.py --program campaign --generated <dir> --print-pins   (after an SDK update: the new pins)
"""
import argparse
import glob
import hashlib
import os
import re
import sys

# The roots: the draw, the cell callback, and the AddNodes (the generic class's, the old classes' simple ones that
# world_pass.cpp's kSimpleAddNodes also ports, the eight it doesn't, and the bare blr 0x82144CA8 [0x8215CA98]), and the
# one virtual call an AddNode makes through its own new node: 0x820D8D40 [0x820EADE0] makes a node of vtable 0x82002E80
# [0x82002EC0] and 0x820D9020 [0x820EB0C0] calls that vtable's fifth entry, 0x820D8D88 [0x820EAE28] (read from the
# image), which sorts the node into a list.
PROGRAMS = {
    'campaign': dict(prefix='cod3_recomp', table='cod3_init.cpp', guard='!defined(COD3_MP)', draw='82429478',
                     roots=['82429478', '8241FCE8', '82145088', '82144CA8', '820D8D88',
                            '820D4448', '820D5B30', '820D68A0', '820D8D40', '820DBED8', '820DC4F8', '820E3D78',
                            '820E77C8',
                            '820D4EE8', '820D7778', '820D8300', '820D96C8', '820D9EC0', '820DA698', '820DCD70',
                            '820DD5F8', '820DDE18', '820DE7C0', '820DEE48', '820DF910', '820E00E0', '820E03F0',
                            '820E0A30', '820E16D0', '820E0F10', '820E2540', '820E2918', '820E3020', '820E4AD0',
                            '820E5760', '820E5FB8', '820E6BD8']),
    'cod3mp': dict(prefix='cod3mp_recomp', table='cod3mp_init.cpp', guard='defined(COD3_MP)', draw='82440358',
                   roots=['82440358', '82437C78', '8215CE50', '8215CA98', '820EAE28',
                          '820E65A8', '820E7CD8', '820E8980', '820EADE0', '820EDF70', '820EE590', '820F5DB8',
                          '820F97F8',
                          '820E7090', '820E9868', '820EA3F0', '820EB768', '820EBF60', '820EC738', '820EEE08',
                          '820EF648', '820EFE68', '820F0810', '820F0EE0', '820F19A8', '820F2178', '820F2488',
                          '820F2AC8', '820F3720', '820F2FA8', '820F4580', '820F4958', '820F5060', '820F6B10',
                          '820F77A0', '820F7FF8', '820F8C18']),
}

# The shapes this port was written and proven against (worldpass/tools/model_draw_test.cpp): per function, the
# instruction count and the SHA-256 of its instruction listing and of its transcription. Hashes only: no game code
# is kept here. A recompiler or SDK update that changes a function stops the build here until it is checked again.
# [rexglue-native thread2 helper fixes1207] 2026-12-08 SDK 0353: 0x8241A500 and its cod3mp twin 0x82432360 re-pinned
# (transcription only; the instruction listing is unchanged): their fctidz now saturates at exactly 2^63 ('>=' double(LLONG_MAX)).
# 2026-12-08 (thread2 rALL): transcriptions re-pinned after SDK 0358/0359/0364 rewrote vmaddfp/vnmsubfp/fmadds/vmaxfp/vminfp
# as rex::ppc helper calls (same game code: listing hashes unchanged; fixes1207/rALL-repins.txt).
EXPECTED = {
    'campaign': {
        '820A44C8': (58, '09085ef88ad6788ee2c548db6660693fbf4c34dbaf56e6a1a58586390d975454',
                     '115c500afb34b94c6fabff88c007c3d2a572a1b8e2672a1ca6e8cc6448e09d7d'),
        '820C1A18': (51, '9fd44f71d1634efb5aa9acb85d960549c32115c14f02d3b521eb3c44cd256736',
                     '0ee749d4354ac1ddb24f54813875819657d018f1a6f1831b2fc3da463b55a9d3'),
        '820C3650': (8, '90fcf0e96497a4fe9f05f595593664e1f182860108f1506d85336c1ac6c19f45',
                     'ebb204b8e15cfd3f5425183b5deb1c847e5b4c58e4b9bdc55a6722f0a9acb5c6'),
        '820D2D18': (33, 'bdd7c5e69280622971cdb6b41f4c252a61aea8d9092c7154516ff586aa38a536',
                     'a26296c4eaefb87b41efd5cb9271ce3b81be220e8b097ad5a69cf7ed3c9030c4'),
        '820D2DB0': (11, 'f40d98a41e9cd4ca5c902eecf3367337584d0da6c4b502e7309f75ae1f4ef703',
                     '5da926558c52755d69ef0ce0a80df509a0b02a454022bbcc4fabf889ef3533e1'),
        '820D4448': (63, '5dbbda2081d84e21d0c3f012569bf642c70c83531d19959f771f3673c227b258',
                     '76aba7681e1917304fecb7886dd4a76448d7f8aee4ec34143dbbab7fbb8f6bd7'),
        '820D4810': (37, 'dc35779691c9ee08c7d698e959c0687ce32739d31242a0b4812b8d88507e65a9',
                     'd9eda7d08ff89a6db202a73a7ef72c7e23a4cd7e47b0af0683ded79c54982f6c'),
        '820D4EE8': (33, 'b3c66eb23bedea497242fac4fe471ae6d94515a57fc8d80cd038da35398cf3fd',
                     '091db3412c5cf842d399de68247edf75a29f3f7a0fbae391f002d835faa5e63d'),
        '820D5B30': (66, 'dfdba1e66d2fa8aba967bc14bc581158eb5905243296304e141bb796f3175635',
                     'e4903ad8d1617239caf79cf2d1b375b76108ace6b3d311745a9eac5f2f836256'),
        '820D68A0': (34, 'f0a2356396d5d78bdf64ec915a50c4b7f7f13800cd874b5a86746dea4cd3ab7f',
                     '4b3f9c9968d46c202686594fd8a5d2be9d156bf6df53b8b9a6da87ea61f51279'),
        '820D7778': (31, 'e0062413da65931784b1584a53bb499abc9dbc494dcf010d93fc17fd6f5bd474',
                     'cc2624277837cf7e043c5662c6943a081f63991ff1a9edd40f7c30869e7903dc'),
        '820D8300': (31, 'd999a65dd0ddde61cee3255f0aee0a93abfd3e8342c6a8b4661c2611b32735ed',
                     'd633a69ad7bb1627daf1eeb12c6b0e135a12953b8b9ce536984e8295a4197796'),
        '820D8D40': (18, 'db86dbfd8d0d06419bbaae1fe4d382fc4cda17786a6cfc4a224e578e6a36b0c0',
                     '09e73551b028b2ca62e919f14465484a04753f3b6fa20d202f5f00e7ac8cc880'),
        '820D8D88': (60, '56ad9e46902a48f80b2b23bcb465c65f49341a59afbf1057797b300bf4233c37',
                     'bf68bbcb36393d4618a78195b9c23a5ec43b022b094032b1f86313c529a95f16'),
        '820D9020': (60, '78ef164ade14ecc2b557ff66592d5c3f78fbeac5b13e822d27631ea7030b8480',
                     '668608bd6e10cd75b0dec245cf5d6f1fcb89d4eaf75147bd9dccb3dfd786c03f'),
        '820D96C8': (31, '8e5a40a01084544c48eda6cc3d15909ca0ab1a2558bf002353f066def318841e',
                     '9efc656345c9ca5f65a3e8d45f60762f6c392dfe4148a390eda5570184831015'),
        '820D9EC0': (31, 'ca1eb7216d52edf0e626255c7990efb3ce46a990ece5afc65e4ba353eb8f9e74',
                     'f5a77266e2d5db7275999c404f9082a45a85d3abaee36acc8234904d20e7a839'),
        '820DA698': (31, '713abdbb445736506076f409fd08d745f4d0aaa01b422362afee6c8d2d22f046',
                     '5ada3efe5e965f951750d4e0ba7f5ae9a9a409ab593e1a04a868721270593d95'),
        '820DBED8': (47, '7245fe26ef37f9842a1aaa4271d9345a5e6017fd10258b9db46223988009801f',
                     '11aec9b8599a0e3c970a20f32c12ef48a308e97d5fba04c2bb0017e5fb5b5a85'),
        '820DC4F8': (66, '226190a70ee056a83c1fe044d7610c063c8e3d4973a21c864b91244b8787ed55',
                     'c1e0fd5a9fc095db8b6a1d195e9e56bfba7ebd63ab8c40f20b55fdca07938eee'),
        '820DCD70': (33, '7b726c245f2892cb20facd87beeac91cb8ac6fb0fb8d28db0f37885457c2a436',
                     '2f08c94694074cd95cc123ebda9a939e0b1064b6f1d2b35c45ead499bc869fc9'),
        '820DD5F8': (31, 'd9ce6a051729145ea15d27b73a5e8e219e8ed712773a56bccf32d43d842fe5ca',
                     '72a0de7c8a8c39a79244efa52b895b17d3b67622a157888842e3c07eb2e776f4'),
        '820DDE18': (31, '8e10ac04cabef7056abe9f854c1d67d1bda61d88089ce555a2cc0754c86c7037',
                     'c5bf387e26e3bd3dcdecadc1d0ff0bfb11eb3d14547fbbd4585422692ca84b09'),
        '820DE7C0': (31, '4f790a06c4a2b883950d2abf91a7599ff00743e86769a77d5c9a4fe0ce6b41f0',
                     '2ae2195f0e50358670c4de24696d5d970d5b86c0c73bb7b2e4ad0a745697d3aa'),
        '820DEE48': (31, 'a5decd5b2b8eccd8f8fd8efcfbda9575122b8870d101c137b898561ce27bac9e',
                     'c74a23a8d6c8053d2ec659cbd065203bf2d58313e56f0217ca4ae75ec3ee133c'),
        '820DF910': (31, 'b728e08b70851543e0c0a6e977812061327e766d785ad835fad23864c5712182',
                     'ce683f7d069c1cd5e29f81476abfdb45a55ba5c041881d854ea5f811597f84d2'),
        '820E00E0': (31, 'f52013b19ad1411713cb3a2217cc196b33a28ad263f28d1b7cd79a185c42b9cb',
                     'a43f57c62f4e3d98455a521c6f8a802b9b5ed888f85476fac52f0c141a5a864c'),
        '820E03F0': (33, '7b9352842b90cf1baa1fa58274e5a704abacb133eb5145e2ad16a469c3fa41bf',
                     'be03a48773d071f09a5f60c459dfb37188e5f47ca0aa2ded0700b5723dde12af'),
        '820E0A30': (33, 'df14b3cb452be0dc90b9d4d1cf0a30667093316167739d6b2c3bdbb3c1eb9687',
                     'd1d0a00c6bf62ec02ec6294398a3bf847df30da42b974bbd68ef8d90a780fe77'),
        '820E0F10': (29, 'b1052f59e9926f96718c65519b9703be71761ae0bff2a494c735dae0c9ab935a',
                     '6a40588f4da0e46a9f916680bdad9f36116e8582575fcdb9830b87023381e088'),
        '820E16D0': (29, 'b026ea67272976181b9ee429859db2c0e8a60ab1fe25955a8a8fe3f1d8401dc0',
                     '54d30a3791dfba8ae31c6d490ddfe3d37b87389631743a7bc6333f03ddcae85c'),
        '820E2540': (29, '607ba5ec205801cc1a97f61c9898b30263ec0febeccd59d21ebd3f8b0fe22049',
                     '893de4ab50d1b1c6523fcdb4f71923f9fa92d590be2bf84ee8f6ce50e2618ecb'),
        '820E2918': (46, '3aa4edaff4dc9c3d47650548a5ad1c41f4dd3480905fac0e548c1ebe904a1a3c',
                     '787187493b850ecd58a77c9b638ba3f44de6f3cb305d0078299363b724ab566f'),
        '820E3020': (43, '05d174316d3b45b47eb5337684de64f5440c438e7b245377de7f4ff95c64c035',
                     '1ea16417e70993800212f956381e1de9f4a2a4f1050fc15a6b604750f55b8f08'),
        '820E3D78': (50, '1d7ccbfb7661a5cfdfdb1b698093d4f41314d0f926c09c5e4f7c2956787b019c',
                     '0b6a141f65d2313243785d10afc0208b9534e39a0222de22a1fe28fa5275242a'),
        '820E4AD0': (43, '98ad13e1590b5f75a57422aefbbc9e737661aa700e87ae3ec24a0251b5f6af4f',
                     'e9203db28815c9e6f8976eb1ec2e7992e970a616d59c15cbaeeaa4cc02c7e28a'),
        '820E5760': (31, '6b5b700efd4d796b19f8b7501c3343bdb7d7cd97360559050d0e39f91e81290a',
                     '6ce91947483bba178723d18aa2a512028e33ab0800afee4726aa731d5fa161ce'),
        '820E5FB8': (46, '3bb8ecc707f9b63987d5cc2d12e067a5992c4b4e2faf9c33fd0bc6b9dcd248b8',
                     '6e1ff0addd26b82eb1f0ad2d00faad7b02936956e5eb207c0b86ad1263ee910e'),
        '820E6BD8': (31, '22d2daf4ab5ad450edd4eab2805f39ec05a9c594c46a69b739ff0e67711eb58c',
                     'f146d4ad8df1cbb53fe4711ad30ba57679d87cbbfb024a4d8962b4880f5b87ea'),
        '820E77C8': (37, '64e0a8a95c7115dfa5fcdc14eb14bd08e3e58f58478233bdf6b09ba44170e74d',
                     'f2ba10aea272012dcf9840a111c398d0c87613cb26e9f24b41c360826807a66b'),
        '8212B600': (40, '3567060ae9d9ef29564d71b363bd11d62d709f6783f1b457a5c5e5cbfb9d30b5',
                     'ae088009e71d2aacac922747761c4232f8ae7305002a0d4e141587daced598ed'),
        '8212B6A0': (40, '6ec16f1879499f13cbbe7792112ec979c120e96cb142eebe7a94fd3e60122562',
                     '87253d36eeb957ee082dac7fe0fb5dbc66caa9a109b08e85fad1481f9761887a'),
        '8212B740': (53, 'b762d7361e10cc4f3dfb2d6916ec9f2d9afb94906bd63a5d1da477a4abfd73ca',
                     'de10b0c4d3f3c7935ab514b652a0552bf9bbdb19baa7a95b4e0ffceff3cf93dc'),
        '8212B8D8': (206, '43e8939468a1989158241cc608f59d3c1e5562b1422a655e7ae2a665b38c7723',
                     '15a90c446e021c4aa48f2ef6a2f81bf490c242a98b8bc0d1c8d028ee66c846fb'),
        '8212BC10': (93, '4e62e164668c62d59e4c1c6fa9bc23257a2155472977848f8274c86fde020448',
                     '88f7f99e24ca614fae9cf881556137d4f32a602375fa554164473b4ad1418bba'),
        '8212C700': (633, 'a495d57d352654e18257fe06eac63ddda8420c7436263f330ef5ad5ad068387e',
                     '1ae75af71c82e6f22d6bcb2249d1c854593dce8be90ff5f000a3e80953763618'),
        '8212D0E8': (6, 'ff08df0593e5ade225124663b2866b7b7f98284d3a489fcc9415195946030514',
                     '33cd3a617069ab0e591aa769a4d8b28b626eb6feecd99d7b653b49b68bb26c17'),
        '82144CA8': (1, '16e637c81d6137897b570965f794f4414c3f7d82ca20fa9604792806f2aa93b6',
                     'c127bc0618463a43be6b6c53eb0af7b21c73a8266fbf4c64b5598543ea9940ad'),
        '82145088': (249, '9e133e0da4722b4e212b38e010df0723acd1450cd7f98a89c4a893bb5e9af779',
                     'ec86c2d0b0dc6b6c119660abcca73191da5ae7c39b73e1df64487b8911754c21'),
        '8214C2B8': (47, '73fcff89a8b2b17f2052fe245e21fcc5b30021829b69782d061d53b0174354f0',
                     'efeac6a56d17bc73f551af93e1a7ee8fbd3fb73d3c260dd26e4f457ba22e0491'),
        '8214C708': (64, 'f466414345123b88703f590f701eb7c54af9e9e800c28f6817c5e4814bb01a27',
                     '9a194e055e0dd10573b82b1dcc732374a3d5862174426894aab347dbb089d3c2'),
        '8214C808': (53, '74398bbfb2e0e8c38da424b59478b09fc60c808a85fd99289295ed031fbc7070',
                     'a6493aa2eeb11902fdebb7469e2b3ac699e90c0a3679a68372e5df8fa6a4724c'),
        '8214CD00': (272, '7cebcb1eb13f4854c0c66ec0ba936042d754820293cc2c879568bc68abaec438',
                     'a11022a230758a065e37821fa9b906e12af4234612e4c52934c0b30de5eb10f8'),
        '8214D140': (21, 'f0702e8f9d7d1ee6fee319986447ed90adca78e695bdde705fe16f1368be04fb',
                     '25cdbc643b25eb4302b1ec7746346051e508430b170281dcd6b5177df8b20da6'),
        '8214E848': (1, '16e637c81d6137897b570965f794f4414c3f7d82ca20fa9604792806f2aa93b6',
                     '1e39ca819fb6e15bb9e9d0da1512aaf3a68b4b88192e203e1b9991c9e02985c3'),
        '8214ECF8': (38, '5d9d479066ed100353de57c8e0b7f6b870847d7068bcc16e510edb01f4fa3b19',
                     'dabf8409f7ad3e3117e5321f83ce3977ecc9d75c2d6801b034e6e8f693b4b2f8'),
        '8214FEC0': (20, '42415988cd7d0e3d5eebda450a008ac02dd53d22e8c608634076c85dc905e5ec',
                     '231ce2901c5c99bb0167ac5e029300b1df699f9166438c9827d05669b144d53f'),
        '8214FF10': (30, 'ca49feeebf103074b6e2279f9e239f9bb23b59351648d9da55e1cbff305135d4',
                     'ac0f1d2d012bcdec30b5ea727577e8622c87c0b1a26e59d75a7a29a157deffb9'),
        '82150A20': (26, '5277c1085c531d36e3831939620f83930eb7c703ca7d419227f2e8ecce8f0f74',
                     '0d3b44e1a60f41ac8cf5dd95ba8d0a298c450ea654eacc952d0d7020a7fa9a6f'),
        '82150A88': (23, '619482b6df40e72881125792d57ea6f833c9c2ec2fc343b69a18c91ebb8d15a3',
                     'e25ca15576b6377ddb62f7896b25918b4855e79257e4823bbbdf003f50f37476'),
        '821605F8': (19, 'ead89c809ad9b054478527493cb91aecc4860e2c1e907c037a2aa45e3eb865ea',
                     '39c9081819fb915ff7e79c92e48deef758c39f7a5347d1b11c3ec3bef02830c8'),
        '8234F27C': (13, '932fbf8cf1e8b2b954793b184e92c662c4f2b6a44b3dead1d181cd55b3164327',
                     '745cead30d88a53ae21dc168ed58bd34af7a99a3ff3ef8a61224e5afb6c61740'),
        '8234F280': (12, 'ea2ce74cc1cc3428efe6bc9b27454429ec97cc5cc8d36056797a79515fc9de88',
                     '600c6fa0a78929aea1f6b70eb45ae916c89fc210d0805a4bf4555f14f314ff8d'),
        '8234F284': (11, '768930c02ba55df7994ead6e2d153d6bce68453bae3596cdc8fd507e740d5f0a',
                     '8d379dc1cc42c398382819ad25bb55c9a4652b94c96b1191a4269119a0a741f5'),
        '8234F28C': (9, 'd6774639d6ff0c44e8e8feb28be166c43597a099444dcf629d8bd48ff9e9985d',
                     '893db3d24f319cf0e30a168b4bdbca7eceeed62f1db88ed525611c7b9f53ab08'),
        '8234F290': (8, '2b1063afaafdbcde70964be602f53fe0b61418ee87c2e472537aa1c11e660731',
                     '61d2f6eb2f8a781f7f62b8a222d25d2cba84ed9da2e2d628c1f3f52a535b1600'),
        '8234F294': (7, '599f18c59d51362cda8a13b67db1d0b162878bff7e0734df1f17b4e3d092fd9a',
                     'cdd38ca96e33e8c8818f5bb643f408a90d8e953f32ff8f6841f1ed24debae3a2'),
        '8234F298': (6, '15d418dbedfee8f59e7566227ffa83b5354161b1d9834cdcf02bbb2e2dbd10f2',
                     'fe9633d3b147a467f81b9292f04a6eb1c0e2e467450bf8eb7de535ecec71c0e7'),
        '8234F2CC': (14, '86ceabe59c02925337aa260e5c878998888cdb4669a3e553be935e1cab15648f',
                     '81df28aaac839b1fc2b3e815694fb4e7fd1b900f2d047cc94c57d2433f790fdd'),
        '8234F2D0': (13, '5a1773ac5b714a561e1f425aa66f55ce168dfce0d6ece6a947825bb70bc5b2db',
                     '2d9d68b4af60b8158e13bd46158d5fcd1acdb53a23d7f36d04c040ec21b0a157'),
        '8234F2D4': (12, '84075eb57e294d3c7db7a11c2540c0b53c57d6ad58a238449728c6922892bf20',
                     'db9451c319e5e089325c5d9ad75c8687b3378d6903ac519b94e25273ecaa3d13'),
        '8234F2DC': (10, '015e17e4426374d0accd173f53f1e53e169ade861250d89391ff20975a7e1d5b',
                     '6d5e9d94f25f0d918c4db0204a7420875875f4e02b7a2f7cd95e8f9f6c4fdf46'),
        '8234F2E0': (9, '18a8ea845ae8b7497a4040046b5554c1dfb2611a89b68259731ff8ee181d02b0',
                     'db83b41a8e7903624ebed32503d694d8b8a8bd64aa6595bc5822a73ec955c98b'),
        '8234F2E4': (8, 'a85c50b40da37071eb9d9b65c684017cdeebf1e0f97e4c90c0578ebbe1ea3ae3',
                     '076b417196ca48571a8f2b865763db39ed37f582e30257b378b7ae811ac9e5df'),
        '8234F2E8': (7, '42e54a9e415b2300ec37d96b01c2aa499767e7e5772b8fa0ad47a614ab1cbe95',
                     'ed4b591d6583fbcba44c76884547748b5dd9e9cad66d569b30e3ed718989713b'),
        '8234F9EC': (12, '6d130b6d14004a4077a5f2650d2ecd5af6990e512936eb4eaa2ba6d41ddb546b',
                     '85d41a6f0457856f744a1d384541fa8ff15a9fd42cdf8e67c2e38a3080ef5ce0'),
        '8234FA08': (5, '4d229ed83592d67755da6b55aebb89dc950f9d7c21a3bf03e3b4cd76af77ad46',
                     '971c3f4b2716ad6af5970296262dd5881dcc40b32e8b8c04b5d89f626448558d'),
        '8234FA38': (12, 'b00b0fccf08b094021c2bfd760ec23c3deb62fb7fa6f9172fca6c5e7204715ac',
                     'e96625e595d1e581798d67f10b0bd122aff8fdbaa34c547e8ca0fac10be0d1ee'),
        '8234FA54': (5, '0e0a6688eb7356f75255683de080702e6af2250f85760c1ddeac8eb8a0eaf61c',
                     '27f83aa9ead3adee91c964f293c7703630e55c859a7e72a3f9c2eb73e399f8f8'),
        '8234FCE4': (9, 'aac2dce32b716e768089ff0d2a95b0ff3d3d0af2e9ed83c25b6ba26e2b63739a',
                     '0ec55aa9b277fe1fb67be4098c5dbd0532fa97f11870d750878ccc01bda4ded9'),
        '8234FF7C': (9, '04965302ca86f96f570270ea228cafeeb76a75ed3d12dffc92340b7be5fb4aa6',
                     '2a196f72533d5c70a0e9364731f3cbb99117018398d2ee2155b798262a396b08'),
        '82417D58': (38, 'b58af1b52ccc87523f4d670e6de4f0cca8e94b0b5a8931a68cda1570474308fc',
                     '023a0fefb7fb7d3fc9cc0ff612a9240b74f75610e2b47cd61a507da2577034c6'),
        '82418E50': (41, '70f15e7681ce8fc2f963a44c2026a7e8bf67978a81d10d1706545fad0b59dd79',
                     '42525eca641bf46d007d0bd7978a9d43041403bb369043daef07b33620a89c48'),
        '8241A500': (87, '2fba1f737626ff441a9a5ee11cd633fe4d26eb0d0272215c6ff674da3919cc28',
                     'da609a2af634736d3ead53aa418e864426c52a7f0a5168d291d98ff2ed844744'),
        '8241A660': (124, '842b08eae843cbb17c63abbfe67c568ad016c248f951b225b741bbef715a89be',
                     '690c5d008d592abc1871c0b4eac6fd3d526daf5c160a2b26005b9061cc4f9abc'),
        '8241C0F8': (38, '90d06dc0bef3fbd899eb2051c02ebe30628afe0fe4c16c4f46b30ae573c6efeb',
                     'de1baf42616ce49aeabec45d3cda9bf404241ed74067525efb8f5ddad30eab9e'),
        '8241E010': (200, '55a341f5e9ba73472ff8ee8f22e27de5efff38fadc0de3af6ac76cfd226c6784',
                     'd7fde86f91ab61603ea1fafd15e14122bb12075557d74a86f0c0aaade74abb5e'),
        '8241E330': (66, '4b8511dcc790acfb4e4f005a6b0ea18b6357e5f8f3344b299ae60e640a5bf757',
                     '4cfdefd35225cf4e076d339fd70cc42c67bff5ed9d7763d68dc7c60a53cf5d8f'),
        '8241FCE8': (54, 'e803e23f53ceb2edb05cf8b71639d58bac0b779dc7f1f981fab5f34493b08bfa',
                     'e0364f73ea25e0bdff691e0352cae35ee8d51381447a7ea5466b053022a36918'),
        '824224F0': (323, '030d77e29ae8481287d0498e9afb37066735a008f8c9cb0d187904c057627324',
                     '638bf380443ca9812ca936f756355d005e8f66ab757950124deda41bd77dcba6'),
        '824288B0': (138, 'd96a494b94456cbc8ba2e5991a8e1df45ffa2c1e330548a7adf940a44bb87980',
                     'b13bfddcb8d5f524fff1a874955ef62807ba903a8bf14174f16763c732cb45c7'),
        '82429478': (353, '421b2bbd33ebc04ae955573876f9e6053f14dd6ec4e11b8b05efbfef20fdf3a1',
                     '8b71c347077769119294343e919c3cc4c815444aa7e6ad645e3ae88091751e34'),
        '824F1E20': (38, '4b799546c46c36fd4e4ca2d8bca32a3c3b1b70eec3f4015168c6b49fbbe587ab',
                     'dea1929c23dc14ccf03e00d065b5aa2957d1ebb7c7882f61e7bc7ede1c4f7807'),
        '824F4928': (11, '613700d1a97989f7484d38a5ade3a6b6a53bff8fec37460b90d11499b828e221',
                     '60dda0b2160a138dc1a316452fc877b5d11dfbf928c0c7a224757fbc3e1b0a88'),
    },
    'cod3mp': {
        '820B3920': (58, '85b9cb175e2d689d599d63551119a50e34f1431376c1b051ab7fbb1abf7e9b71',
                     '0a909e71360db042a8156b09f3cdf7d3123e5f25d537db57abf9ca2a4b5c0bf4'),
        '820D2080': (51, '5658a0dce577cb52517665b101a1df4f57efa104cf177f5b1abd2bc995531053',
                     '0e1c173171a47d603c4fc87b66f41c67232dfe78a99bedf89899e47db832d27f'),
        '820D3878': (8, '2034a870afcc0d89df3b3f9e1d2706004d5b115a5a2525ffda4bd2cd56829dfa',
                     'a1de03abf7f0745b5f08131930b77119ddf249280a93f4e1ee28fe21a455f68b'),
        '820E5068': (33, 'c978483af2249ddd411dbb3ac9714a1727182e26038fe1d1f714bf619a39e386',
                     'f502ef8aa17f18e88da65379e6ff5e71a3b188cd3c52c6acf97491cd66d77bd0'),
        '820E5100': (11, 'f40d98a41e9cd4ca5c902eecf3367337584d0da6c4b502e7309f75ae1f4ef703',
                     'f000b0b79dc0c81c9b92e0a9312263619bbf88310a4ebe02ee7c6d3e32729e3a'),
        '820E65A8': (63, 'b261d832a4cc7f3b55fdbc9a67f5fb853201b5a3a337dbd8a3853eedd7fd80c7',
                     '7aa0a25ad850eddd74e7a0f7832566e0c94e1c9aab9bc0a3728775df9cb0065d'),
        '820E6970': (37, 'dc35779691c9ee08c7d698e959c0687ce32739d31242a0b4812b8d88507e65a9',
                     '02a85df78d3d7b96931b681a8e8a2141cd45f9f289fbaa79831f52e68df731ab'),
        '820E7090': (33, '1b6a026c61f282695014fb362519c8e7040150369eddde4cd4711281801a2ee0',
                     'affdfc6f4b24fb8b19bdd420ec41c4b4b7845370ad181e5f94c0866c079114ed'),
        '820E7CD8': (66, '0d25c379e5b36516c50332979f8d8e433b6cccc42f6eacc17b80765ad8a95e81',
                     '253810fe671951911a9af202bee05f8c9f63392ec5e16ad674f2021769cd9e45'),
        '820E8980': (34, '407cd15baf7c04bae21051d01673110e7ca070588815755d99550cf02ca74982',
                     'ffc505962e1c0b9f4bc1059f27d49e99a84d91cdd8d015c7d0b85683a8d86a58'),
        '820E9868': (31, '588ee29e7cbd1e5681c5433ff23cc8ac7ca96bf8418f4339765dc8254b394056',
                     '2003cdc7933e44a99ac6951699867ff18d07bd84e625e7e0d5240d43eb1268a3'),
        '820EA3F0': (31, 'a4d9452cf0936ea1d3a971091c2ba4371c6c9d2f16a5ed79edb1864eb0007fd5',
                     '0214bb2024cf4d37727d7f4b649c07ebd698b873261942fa480bd0f8e8cecc00'),
        '820EADE0': (18, '347b22580f7018e91bb220a6e6a8f72a941f6f3b2e2a3fbe738c343fde1e9b7b',
                     '02bfc08886535f415f3869d0c2a6f346fda04cc91f1a3d0fa04dc2d39f11bc4d'),
        '820EAE28': (60, '3e00a76f246db48dda6eb8d923486afe4d1e5a05f5e2cbfeac14fecf811f67ef',
                     '122b14c93fb9d8f4731af92ac3856f9aa21b67bb23c318f9d1176bd40c899763'),
        '820EB0C0': (60, 'd97624d5e8aaf2d8c7b68755612cc129b2719606546d5f792c9bf4419f38c236',
                     'fce6144760d43ead73f322ee91c1b0437b87c65bce4f5ac30949858801b07e02'),
        '820EB768': (31, '162acafe6a7f5c003ba034598b76cc2827e6c132abf2c793435d612a8b6455f5',
                     '868f1ca4ac1d6e8f81c723a79ba99b2bba3a00dc5a64d60ba466c58832d6262b'),
        '820EBF60': (31, '6a844db4be8ec6198f1c76bc21b51f93bf295ed0603ed02452a64f2c841cb763',
                     '6879127b1ca8df9a231646ccc5650c02ead8153a24145cf5f223a322272edf54'),
        '820EC738': (31, '26c3ae5e9f6f656cd17a9385c41ce16dedbfac0d94db230ec4546201ac6ce0fc',
                     '3621960487e8e5e5632b909d74950379fe0c808e70ac6f02f666e831e4d8c0da'),
        '820EDF70': (47, '5acddce65183c3802414c7fb9c78d83bd83d6fed624157fdc3b5d5ef8e2f5e75',
                     '9d6bc0f05ec1f511179823f7302f72734e5bee826adee40c6c69324af4bf3eab'),
        '820EE590': (66, '4d78e091d921ebe87b38bbcd1d9e671a84c064de6382700e64f3e4ef5d4ccbd4',
                     'f8cca0e4dce863504095426afdaeaf8fdd1aec816bdf82464385471991b16fe1'),
        '820EEE08': (33, 'c4beca7e7ff07e504a71d2eacfbe6ecd6e79b64c1be36e273de850abe9aaba33',
                     '57ef94708d4b7d4b710a422b5c7a52b03d9e9574b449071c33f074969c1aac83'),
        '820EF648': (31, '19edcbe1d46e0c49cb82e9a57a200681954b402a9f5bc77a011fac97c8c56770',
                     'ea5e3077fc94b84d49e9ee23489ed1c65732e1e9ecb7fc9647b0f0c712940e90'),
        '820EFE68': (31, 'df4f723c2bd54850c1bf08b4e23b164011814b31529a5eab8dafd67b0f2f3f2a',
                     '6648ee4c8d662ced2222fbe130bb47468ae0481002b8027adc88ebbf98be8c91'),
        '820F0810': (31, 'ee4e50ec66bfe0578b97decc937e1c5236e70686800904ea635caeb6c0b9b638',
                     'ccf2a52d2a6e5be229beaa18a66f23ca6808fad6e3e707f12e20d561732cf521'),
        '820F0EE0': (31, 'b4eb0455bce7296f368895eafd361591d41fa7d35794d605e601b4c0b22e8a55',
                     'd9711f12dbc2f84eeadb0767e25028de4b40928c0f661902a4d1d82010816352'),
        '820F19A8': (31, '438448ee7aaf1be7abcc7fa3553bbe369c4e89fae980680285f7be74366f3c67',
                     '154d91dd1ad1e02b61db9978fbfa0144a28d47ec40530e3c40369d105e9efd45'),
        '820F2178': (31, 'a22de3477b6533aa63ba9939fcd84a132b79b70a706769e3637791975c246cf8',
                     'a33da32c1b521e9be4bc8d3e4188f36e2a631890762e1027f0eb255978e4435a'),
        '820F2488': (33, '88c4d6390a5ba4b2809f72a35a0f04fd09a702c69839ccd9b1197d1c714162b2',
                     'f227637b4a91b53d45364886537b3ae44992b621b96f4a6b1ecc4dab382ff143'),
        '820F2AC8': (33, '5a0bab239bcc978da3e770b8e218dee8149a4f2e025d182c25e8b7fc8a54ecb9',
                     '30ab5ffa70c73b57ce99c8bf0b7189160c3140d1a5cae6171396220041153c28'),
        '820F2FA8': (29, 'f4372ab600eb02be6ce6cbb748cbf255a35c0a149d607fdaa09415e063b58132',
                     'ca6a1bf9bb55dd8f1b61b7d5bd91d3d44f8a1d4c58111a2944697ab889a93518'),
        '820F3720': (29, '53d84b4a75b696d3577a7c8c76295111988a73feb0f6ae4ff1ed37db03533b60',
                     '0012d218760afbc25f709fb0f3f61b0e3d616e87c02ee8423a465e7f45ce1349'),
        '820F4580': (29, '0a7a07608576eef39314c1e2a842aafa03e8c6f658a41a45d2d272a2c60dfaac',
                     'cb99fdb00ec0ccb43e85509bc1f1dfba75cb249b6074867b067dad0dcc1a4f3b'),
        '820F4958': (46, '27507bfefa1632a7983c9b40b2149e97634bc09f1efc6b00afbccb6a3715a028',
                     'f75942f86cf41d730f8d966f5f8a7b711d7b831e35d48e35cef26e079ee866eb'),
        '820F5060': (43, '60197e67de0371c7ad2a0faac7433db2888e82d9932f76731fb1c6026a55fcb4',
                     '95eb34a77bdd3095734be5bb50c3f7d082a1bf703e7d46fcc971b823b6a9deb3'),
        '820F5DB8': (50, 'eef06ce774ed457d734d5828a50ca1b218916fa08183b6fd9c365c18aace729b',
                     'a8d3fd0ebccc965a20456f906ca502c60c9c2062f6f9e4c8c2283d1b36bc1f4d'),
        '820F6B10': (43, 'c1c4d7d65dd8c6e70f29cba03ad65cbc9dde23f32adb31885a5660930fbc6eca',
                     'f2c9ac345c5f89e1f7c103199186bd5c9911015888de29a73cfba1d26f63d94b'),
        '820F77A0': (31, '8aec0fc6839a9a8fcac63f40e9f558a6022f678eef7095f8273ce22f0396236b',
                     '647401b07972af6bec9799a4801b2229e7265311d7606d761927f02e3c48ceb6'),
        '820F7FF8': (46, '76d4206803d3f9f4d4507b62ef4f8a82c73861545577ce0b1e497009714adfff',
                     '68ca0ff7d3fd8a75e04dbb69390ddc09840c127f195d239c52b6277183d1e88d'),
        '820F8C18': (31, 'dd21d4b9e5ea34c2648d3276b52838778ade069eaa47bd5cef65bab597cb58d8',
                     'f55e3f1099b9b3a5c224d60652e38c6c513f673c12ed696fedfc3c95b5762006'),
        '820F97F8': (37, 'fa381636f301f36a99ca66364a05aa7b45d7c730fed5de0086d699ef679e12a6',
                     '4fd85dd539ad4358a35009e3945ca982ded9e3e2a95ad300b3646bd3fc2051f0'),
        '82144668': (40, 'eac1edfebc58c08e533bfbaa6bf14f96e9f040fd29c6f254bc2b4ef38b3aa152',
                     '8c3c3abc07735b1c010c7adbbac9d012f0526102b156020c1132674841b3704f'),
        '82144708': (40, '3092d18b991709db79ab14a72be7dfe9d4f642e7806933509073723f8498b01c',
                     '622840fb5c51f852337818d4b6f9d2ff7b8eed240f64350d2882c2b24db2defa'),
        '821447A8': (53, '46a95799cc3ae5bff3e6134cabfa4dd5085f567e4d612134ce5f919f934045bb',
                     '82fc527e9f4015afaf60045a052fc3b50271094617645349f96dd7de2e4a49d5'),
        '82144940': (206, '13afaf376bded6de91a1d8651395accc1be7217df4b6e688191f1750d90e747e',
                     '0a3aeccdafd9abf3c1063c83d285cf6b3f94ed22d17ed23c9b22643e1edfddfd'),
        '82144C78': (93, 'ffd26a34c739d870e3ae0dab7435a6b715a8f6c781120ebe4930b0a14da73cf7',
                     'edd3aa353eb124a3feda3e3567559c7647558848826d6b596655662c93216aaa'),
        '82145768': (633, '4a77b720e7b576e25ee14f14456c316d31179aa1ddfb6cdd5aa9a71d5a17fa98',
                     'dbe563f93265daaf74c897319f98a874cb5c5aaa1198bdf954ae03d673a54875'),
        '82146150': (6, '7a034dbf50790bd98503327c0ae2fdc73e64293c0d212d0f21a499e736556fc3',
                     '8e9c6e2aaf6d586d963e0fafa2bad5aecc20071d782d752f1c23fb9de03857e0'),
        '8215CA98': (1, '16e637c81d6137897b570965f794f4414c3f7d82ca20fa9604792806f2aa93b6',
                     'a3d5fbe7802a431de16124e6a1ae2c0a5f88f33a84b4a2936ff15268a10257d7'),
        '8215CE50': (230, '7ecfb26823bd3d3287722f1bd845caa7da756378f082d9b3353c575c87b7fa20',
                     'd6b86daefe44b25432555bec27fe0dd3f86f7de606543edf5e9073fe90cfc183'),
        '82164160': (47, '240ba6b5ad0db1b31964230030272e6699ff69de46e786a943dee0c214c970cf',
                     '4dbf4b5cb664d0ff5504f0cb7dbcb8e64683d636c85193f27dbc23f5401c5af3'),
        '821645B0': (64, '52195491359e83986f9ab03888e4f717a4bba957be73aca005824fcdd4ae60a2',
                     '56832bee8cd3048adacb80444d30877070faa486de117976dd098fde539a32df'),
        '821646B0': (53, '496c0dbe9ae1d6beaf765c78a4847e90ad720081f7c7b06c4d3b7fc18baf56ed',
                     '08d1cc42647f2f8597ee3eed47aa2921a3b94be7e4e31763ac6bf690a14eb1bf'),
        '82164BA8': (272, '2252dbb2647437643e184d285247d5bd82d7cc4aad54f1f99222d70daaedec62',
                     '83dc51342283da034c9c49136d2c51d771979c7a302cf17c0721094f818ab85d'),
        '82164FE8': (21, '9a7c5d82c014b8b1d7a56637a42f2eca3385fc9808069a7964f92e23d4ab47b9',
                     '52fb6617cfa5af421e9b459ecc9c1f73395337d27ab4bbff2f7dcffb5afff8e4'),
        '82166718': (1, '16e637c81d6137897b570965f794f4414c3f7d82ca20fa9604792806f2aa93b6',
                     'f992bd543b225c9f446e326d70c1d930d385f2a187df0021366b94fa5ffdf237'),
        '82166BC8': (38, '4f3d6a2a54051b5fddc4f37b5bd23cf5117d03e8493ba39b5e80e8214df94ffb',
                     'f21077deddff8b1ea83e87eceb09c760418476260cf44c34cbf438ca1b1fc006'),
        '82167DD8': (20, '8a876778d4c0aa8403b39ce659b3f22dea263abaaeafac5e63476b3a94e6c4a3',
                     '77a9ee6ce87c6126b2142a3286aed786b82670e9073f01107691c8a861a5ef65'),
        '82167E28': (30, '26dfcc28527adb6a50159b507ef8f9adcd93517bf4944b1643de18b589c5fc91',
                     'e879727b5fb7ef9fad0976cc51cc58b6729630f2f53d8b101329c4b485562825'),
        '82168938': (26, '342b34581d981c078b20dba6db3d11ac9d4fc00ea8b759d8dbbc103434d14a84',
                     '2bebcab77d4494ea2f347845c9b0a57f6a46ecde0dc614ba679624e0cd002161'),
        '821689A0': (23, '31863cd97654c3e2bd0facfd2dbda7529a8d79139b4f7462ca48d644364766d5',
                     '0d4e96b7c2dc2a1ab9be0fc34fbcd3e2c01c61f7b971a53324807faf63453999'),
        '82178338': (19, 'ee86a991aed0506b001b46760b1231b5ef07fe309ebc8433781d00cb81a7e47f',
                     '566274a5e501af16e9b6bd714cf51a8489884b329d081210ff8cef4873ec3420'),
        '8231E6DC': (13, '932fbf8cf1e8b2b954793b184e92c662c4f2b6a44b3dead1d181cd55b3164327',
                     '99e3917bbfae70d8a4ca1f8be38cdb1114348d3a8bd45b032ff95787f94a06e3'),
        '8231E6E0': (12, 'ea2ce74cc1cc3428efe6bc9b27454429ec97cc5cc8d36056797a79515fc9de88',
                     '9b03ee0e11a98fe62569268d20f7d764cce1fc02a20a146b2ae64ca92f854146'),
        '8231E6E4': (11, '768930c02ba55df7994ead6e2d153d6bce68453bae3596cdc8fd507e740d5f0a',
                     '1839fa6d75805c75349d8da02613f0bc86d254cd84d27c14089676f2be88b0df'),
        '8231E6EC': (9, 'd6774639d6ff0c44e8e8feb28be166c43597a099444dcf629d8bd48ff9e9985d',
                     'a42cac67fc95e3ca13fc4aad445df0f73610c746c8f53906ddf1e99fe07f38c3'),
        '8231E6F0': (8, '2b1063afaafdbcde70964be602f53fe0b61418ee87c2e472537aa1c11e660731',
                     '958a2eac502074f062ae65b92baebb6767a8adb5fb7a1e8f57b77d7c0f1db3c6'),
        '8231E6F4': (7, '599f18c59d51362cda8a13b67db1d0b162878bff7e0734df1f17b4e3d092fd9a',
                     'c3f4477343b42b9d36a534c379cfe867d2c71acaa8706ed95b6ceda4d582a945'),
        '8231E6F8': (6, '15d418dbedfee8f59e7566227ffa83b5354161b1d9834cdcf02bbb2e2dbd10f2',
                     'eaad73c3bd985508c7caecbc86377914be0a98fcf368b87c8280b43f24453b9b'),
        '8231E72C': (14, '86ceabe59c02925337aa260e5c878998888cdb4669a3e553be935e1cab15648f',
                     'ffe64b620021d92ec47d9903b57ff77e27c7f36b136c2c187da020405fee4ce5'),
        '8231E730': (13, '5a1773ac5b714a561e1f425aa66f55ce168dfce0d6ece6a947825bb70bc5b2db',
                     '8516b6386b779deacdf052f9ad41043680d8448ba03114a0cf75276c90543690'),
        '8231E734': (12, '84075eb57e294d3c7db7a11c2540c0b53c57d6ad58a238449728c6922892bf20',
                     'a6deb2068f8e00102bad231ca8b2be17fa21a6b5da5ba558786e4e91d6ae1300'),
        '8231E73C': (10, '015e17e4426374d0accd173f53f1e53e169ade861250d89391ff20975a7e1d5b',
                     '8db205956c3bfe81bc6e649864aa420fe7c282e5f0bfbb7b79b6fa2ea11a4d6c'),
        '8231E740': (9, '18a8ea845ae8b7497a4040046b5554c1dfb2611a89b68259731ff8ee181d02b0',
                     '604f572d12d53393120a33f0c471f26634b22caa9ae841b5388676eec68e867b'),
        '8231E744': (8, 'a85c50b40da37071eb9d9b65c684017cdeebf1e0f97e4c90c0578ebbe1ea3ae3',
                     '5fead0e15061326f135bd1d7836f1449b7c3dfa852558d7479d40c49e2e1718a'),
        '8231E748': (7, '42e54a9e415b2300ec37d96b01c2aa499767e7e5772b8fa0ad47a614ab1cbe95',
                     'c4ca7ab2d72424287a699adcc9e81c6228ac704c62e5f4ebf8ae56bf04bccf6a'),
        '8231EE4C': (12, '6d130b6d14004a4077a5f2650d2ecd5af6990e512936eb4eaa2ba6d41ddb546b',
                     '896442ff921c2dbbbc768051e851f1bf1c357298fa986e75e41c1a3c1b83bf22'),
        '8231EE68': (5, '4d229ed83592d67755da6b55aebb89dc950f9d7c21a3bf03e3b4cd76af77ad46',
                     '72042bad923f4c948e65fdea82e64097739a1f6bd144daa30816039be3de8746'),
        '8231EE98': (12, 'b00b0fccf08b094021c2bfd760ec23c3deb62fb7fa6f9172fca6c5e7204715ac',
                     '90d6f543d5c7a2117103585724e21ab19212bb041ab9e5c72aa0e99c72194880'),
        '8231EEB4': (5, '0e0a6688eb7356f75255683de080702e6af2250f85760c1ddeac8eb8a0eaf61c',
                     'efe53f1a28f12cdf8516e8d013b5613fa32c3a4deffe775da3be20c5834b6e53'),
        '8231F144': (9, 'aac2dce32b716e768089ff0d2a95b0ff3d3d0af2e9ed83c25b6ba26e2b63739a',
                     '2d449a0b01102b0f0c1602fff9df4fb696ac7bcd2a082a92cc6f3bb5423bcab5'),
        '8231F3DC': (9, '04965302ca86f96f570270ea228cafeeb76a75ed3d12dffc92340b7be5fb4aa6',
                     '9cfb9d7820ee4251e72ff4af2de9a46e7640654afffc249ec417e36519f38601'),
        '8242FE38': (38, 'de28671542315f4ceba71fd942586d2fc53ae31ae128e02a85d28c2b42c24624',
                     'e03b608101bc28f4a360cb8cca3d708e2e196396fa25adbf6ade263e40d44695'),
        '82430C28': (41, '317d480c4296189951a1bff7d8f390130a1fdf61a43c0d41954f1b53e64122d3',
                     '9232e190e9e70b2f51de00b272d519bddf8c410576932cec9d2c4368dd7d8132'),
        '82432360': (87, 'c51a7538962ea41dcebf2db051d4dbdcdbcb3d6e97f4a4ebdbdbeab75727dec8',
                     'fa448278a3f0e787d33cdeffb80ae4faa5c45b7aae3c34f894003070289b9a2c'),
        '824324C0': (124, '79e62a6ffde18118ab4097fe8cadecbdf85b73313aaa63d52eacd27f44d4998e',
                     'f32c0e672698643be188441710ec6b11b62cecca32ab43bc2d2411f04e0925bb'),
        '82433E68': (38, '3bdd00cac2a78a26698974e860ac24399a077e9c5f951c7848fadc0943f4280c',
                     'aa64c794cad7732e2a07f4ed53961dd1ad63f77b8f3fea4cd25ee6bc0db13d73'),
        '82435D30': (200, '28af909338ce821f82cc89b39b127b20d7910095f3af31ec8f5d3c25eee8b7ad',
                     '28638dcc45f2181c2a090441b6712dbbd3ac63c10e159cd9a163fa9337bb6547'),
        '82436050': (66, '158300917951b7994b05a90ab8babb29104f29937dbc8a0a9a9ce15587f2d291',
                     '236b3fd843c511c7027288a26b06b5b28099d2bb5e030c3dcd6e6472d5a81798'),
        '82437C78': (54, '413c84813c78408315a9f6b60e379ca0f08059d8c19f5a753f3e89b1699a3352',
                     'aeb154f7179f64c14977b5af9eb7f5f4aa300c2cc5c905d866497d3d1905ba48'),
        '8243A550': (324, 'dd6e1d1e9992b6f95cf13643ec227af26e7403df94f34eafe83cc7fe4fa633d1',
                     '17c9bd8fd8bb516c9bb6cce2f62153b90d79cfd62ed456b47e8ed4b20f85f02c'),
        '8243F790': (138, '2d798ffca55ca37de61d9226e97867b1b450e90aaec228b3ac5acfa6cd308e39',
                     '3279bbb89c8050334003c3fe24595753d234111c2a289ed0effe0dd2e75c858c'),
        '82440358': (353, '337866a8973f02bec25b006af6f3427ac6594144ad3612b2ca049e003d4dcbfa',
                     '016c15b39a8d7886e6672e199b10e234b4e74afc6a6f677ec5402b402e79817a'),
        '8250D038': (11, 'd6678df8badb187bcf35f8f6c0c3e567dc020af91e3cc9e1898186be2b98ee90',
                     '91e4cd248e03fb6a31edd80af95e4dcec9865c4708f97e6671b317592236f8b8'),
    },
}

LOAD16 = re.compile(r'simde_mm_load_si128\(\(simde__m128i\*\)REX_RAW_ADDR\(([^()]*(?:\([^()]*\))?[^()]*)\)\)')
STORE16 = re.compile(r'simde_mm_store_si128\(\(simde__m128i\*\)REX_RAW_ADDR\(([^()]*(?:\([^()]*\))?[^()]*)\), (.*)\);$')
ZERO = re.compile(r'memset\(\(void\*\)REX_RAW_ADDR\(([^()]*(?:\([^()]*\))?[^()]*)\), 0, (\d+)\);')
SCALAR = re.compile(r'REX_(LOAD|STORE)_(U8|U16|U32|U64)\(')
INDIRECT = re.compile(r'REX_CALL_INDIRECT_FUNC\(([^;]*)\);')
CALL = re.compile(r'^(\s*)(\w+)\(ctx, base\);\s*$')
MAPPING = re.compile(r'^\s*\{ 0x([0-9A-F]{8}), (\w+) \},$', re.M)
DEFINE = re.compile(r'^DEFINE_REX_FUNC\((\w+)\) \{\n', re.M)
INSTRUCTION = re.compile(r'^\s*// [a-z]')


class Refused(Exception):
    pass


def index(files):
    """Every generated function's own lines, by name."""
    bodies = {}
    for path in files:
        with open(path, encoding='utf-8') as f:
            text = f.read()
        for m in DEFINE.finditer(text):
            name = m.group(1)
            end = text.find('\n}\n', m.end())
            if end < 0:
                raise Refused('%s in %s has no closing brace' % (name, os.path.basename(path)))
            if name in bodies:
                raise Refused('%s is defined more than once in the recompiler output' % name)
            bodies[name] = text[m.end():end].split('\n')
    return bodies


def mapping(path):
    """The recompiler's own address table (<program>_init.cpp): every function's guest address and its C++ name, which
    is sub_<address> or the name the symbol maps (names.toml, symbols.toml) gave it."""
    if not os.path.isfile(path):
        raise Refused('%s does not exist (run the recompiler first)' % path)
    with open(path, encoding='utf-8') as f:
        pairs = MAPPING.findall(f.read())
    if not pairs:
        raise Refused('%s has no address table' % os.path.basename(path))
    by_name = {}
    for address, name in pairs:
        by_name.setdefault(name, address)
    return {address: name for address, name in pairs}, by_name


def transcribe(bodies, name, done, out, shapes):
    if name in done:
        return
    done.add(name)
    if name not in bodies:
        raise Refused('%s was not found in the recompiler output' % name)
    lines = bodies[name]
    instructions = [line.strip() for line in lines if INSTRUCTION.match(line)]
    callees = []
    text = ['// %s' % name, 'static void Md_%s(PPCContext& ctx, DrawMemory& m) {' % name]
    for line in lines:
        if 'REX_FUNC_PROLOGUE' in line:
            continue
        c = CALL.match(line)
        if c:
            callee = c.group(2)
            callees.append(callee)
            text.append('%sMd_%s(ctx, m);' % (c.group(1), callee))
            continue
        line = STORE16.sub(lambda s: 'm.Store16(%s, %s);' % (s.group(1), s.group(2)), line)
        line = LOAD16.sub(lambda s: 'm.Load16(%s)' % s.group(1), line)
        line = ZERO.sub(lambda s: 'm.Zero(%s, %s);' % (s.group(1), s.group(2)), line)
        line = INDIRECT.sub(lambda s: 'Md_Indirect(ctx, m, %s);' % s.group(1), line)
        line = SCALAR.sub(lambda s: 'm.%s%s(' % ('Store' if s.group(1) == 'STORE' else 'Load', s.group(2)), line)
        if not line.strip().startswith('//') and ('REX_' in line or re.search(r'\bbase\b', line)):
            raise Refused('%s has a line the port cannot route: %s' % (name, line.strip()[:100]))
        text.append(line)
    text.append('}')
    body = '\n'.join(text)
    shapes[name] = (len(instructions), hashlib.sha256('\n'.join(instructions).encode()).hexdigest(), body)
    out.append((name, body))
    for callee in callees:
        transcribe(bodies, callee, done, out, shapes)


def make(program, generated):
    p = PROGRAMS[program]
    if not os.path.isdir(generated):
        raise Refused('the recompiler output folder %s does not exist (run the recompiler first)' % generated)
    files = sorted(glob.glob(os.path.join(generated, p['prefix'] + '.*.cpp')))
    if not files:
        raise Refused('no %s.*.cpp in %s (run the recompiler first)' % (p['prefix'], generated))
    bodies = index(files)
    by_address, by_name = mapping(os.path.join(generated, p['table']))
    for address in p['roots']:
        if address not in by_address:
            raise Refused('no function at 0x%s in the recompiler\'s address table' % address)
    out, shapes, done = [], {}, set()
    for root in p['roots']:
        transcribe(bodies, by_address[root], done, out, shapes)
    for name in done:
        if name not in by_name and not name.startswith('__'):
            raise Refused('%s has no guest address in the recompiler\'s address table' % name)
    # pins are kept by address (names can change with the symbol maps; the code at an address can't, on one disc)
    def key(name):
        return by_name.get(name, name)

    keyed = {}
    for name, (count, listing, body) in shapes.items():
        # the transcription's hash with every function named by its address, so a new name changes nothing
        neutral = re.sub(r'\b(Md_)?(\w+)\b', lambda w: (w.group(1) or '') + key(w.group(2))
                         if w.group(2) in done else w.group(0), body)
        keyed[key(name)] = (count, listing, hashlib.sha256(neutral.encode()).hexdigest())
    return out, keyed, by_name, by_address


def check(program, shapes):
    expected = EXPECTED[program]
    if not expected:
        raise Refused('no shapes are pinned for %s in gen_model_draw.py' % program)
    if set(shapes) != set(expected):
        raise Refused('the draw calls other functions than the port was proven with: %s more, %s fewer'
                      % (', '.join(sorted(set(shapes) - set(expected))) or 'none',
                         ', '.join(sorted(set(expected) - set(shapes))) or 'none'))
    for name in sorted(shapes):
        count, listing, body = shapes[name]
        want_count, want_listing, want_body = expected[name]
        if count != want_count or listing != want_listing:
            raise Refused('%s is not the game code the port was proven with (%d instructions, listing %s..., expected '
                          '%d, %s...): another disc or recompiler? Re-run the test, then re-pin it (--print-pins)'
                          % (name, count, listing[:12], want_count, want_listing[:12]))
        if body != want_body:
            raise Refused('%s is the same game code, written differently by the recompiler (transcription %s..., '
                          'expected %s...): an SDK update? Re-run the test, then re-pin it (--print-pins)'
                          % (name, body[:12], want_body[:12]))


def render(program, out, by_name, by_address, unpinned):
    p = PROGRAMS[program]
    lines = ['// Made by gen_model_draw.py at build time from this machine\'s recompiler output. DO NOT EDIT; never',
             '// commit or publish it. Included by model_draw.cpp only.', '// clang-format off',
             '#if %s  // %s' % (p['guard'], program)]
    if unpinned:
        lines.append('#define COD3_MODEL_DRAW_UNPINNED 1')
    lines.append('static void Md_Indirect(PPCContext& ctx, DrawMemory& m, uint32_t target);')
    lines += [body.split('\n')[1].replace(' {', ';') for _, body in out]
    lines.append('')
    lines.append('\n\n'.join(body for _, body in out))
    lines.append('')
    lines.append('static void Md_Indirect(PPCContext& ctx, DrawMemory& m, uint32_t target) {')
    lines.append('  switch (target) {')
    for name, _ in sorted(out, key=lambda o: by_name.get(o[0], '')):
        if name in by_name:
            lines.append('    case 0x%su: Md_%s(ctx, m); return;' % (by_name[name], name))
    lines.append('    default: m.Unknown(target); return;')
    lines.append('  }')
    lines.append('}')
    lines.append('static void Md_Draw(PPCContext& ctx, DrawMemory& m) { Md_%s(ctx, m); }' % by_address[p['draw']])
    lines += ['#endif  // %s' % program, '// clang-format on', '']
    return '\n'.join(lines)


def main(argv=None):
    a = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    a.add_argument('--program', choices=sorted(PROGRAMS), required=True)
    a.add_argument('--generated', required=True, help='the recompiler output folder')
    a.add_argument('--out', help='model_draw.inc to write')
    a.add_argument('--print-pins', action='store_true', help='print the EXPECTED lines for this output, write nothing')
    a.add_argument('--unpinned', action='store_true',
                   help='skip the pin check, for the parity build that proves a new SDK\'s form (CMake option '
                        'COD3_MODEL_DRAW_UNPINNED); never for a release')
    args = a.parse_args(argv)
    try:
        out, shapes, by_name, by_address = make(args.program, args.generated)
        if args.print_pins:
            for name in sorted(shapes):
                count, listing, body = shapes[name]
                print("        '%s': (%d, '%s', '%s')," % (name, count, listing, body))
            return 0
        if not args.out:
            raise Refused('--out is needed')
        if args.unpinned:
            print('gen_model_draw.py (%s): UNPINNED: the pin check is off (a parity build only, never a release)'
                  % args.program, file=sys.stderr)
        else:
            check(args.program, shapes)
        text = render(args.program, out, by_name, by_address, args.unpinned)
        os.makedirs(os.path.dirname(os.path.abspath(args.out)), exist_ok=True)
        temporary = args.out + '.part'
        with open(temporary, 'w', encoding='utf-8', newline='\n') as f:
            f.write(text)
        os.replace(temporary, args.out)
        return 0
    except Refused as e:
        print('gen_model_draw.py (%s): refused: %s. model_draw.inc was not made.' % (args.program, e), file=sys.stderr)
        if args.out and os.path.exists(args.out):
            os.remove(args.out)
        return 1


if __name__ == '__main__':
    sys.exit(main())
