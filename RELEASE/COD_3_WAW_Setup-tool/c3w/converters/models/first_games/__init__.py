"""Models straight from the files of Call of Duty, United Offensive and Call of Duty 2.

These games keep a model in small files in their archives (.pk3, .iwd), one folder for each kind:

    xmodel/<model>        which bones, surfaces and materials it is made of      model_file.py
    xmodelparts/<bones>   its joints                                             bones_file.py
    xmodelsurfs/<skin>    its triangles, and the joints that move each corner    surfaces_file.py
    materials/<material>  the pictures of a material (Call of Duty 2 only)       material_file.py
    xanim/<animation>     first-person ones say where the joints are             animation_file.py

GameModels finds the models and puts the files together. FirstPersonJoints explains why the arms need an animation."""
