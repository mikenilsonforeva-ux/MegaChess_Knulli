/* Teaching mode data: 6 lessons, each a list of pages (diagram + short text, English / Russian).
 *   fen   - diagram position
 *   show  - square of a piece whose legal moves are marked with dots ("" = none)
 *   hl    - squares highlighted in blue
 *   demo  - moves played one by one with the A button, "e2e4 e7e5 a7a8q"
 *   mate  - 1 if the final demo position must be checkmate (checked by tools/test_lessons.c)
 * Text uses only characters the bitmap font has: letters, digits, space . , - : ( ) ! + = / ' */
#ifndef LESSONS_H
#define LESSONS_H

typedef struct {
    const char *fen, *show, *hl, *demo;
    int mate;
    const char *title[2], *text[2];
} Page;

#define START_FEN "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1"
#define MIDDLE_FEN "r4rk1/ppp2ppp/8/8/8/8/PPP2PPP/R4RK1 w - - 0 1"

/* ---------------------------------------------------------------- 1. how the pieces move */
static const Page les0[] = {
 { START_FEN, "", "", "", 0,
   { "THE GOAL", "ЦЕЛЬ ИГРЫ" },
   { "Chess is played on a board of 8x8 squares. White moves first, then the players move in turn. The goal is to checkmate: attack the enemy king so that it has no escape. Each side starts with 16 pieces: king, queen, 2 rooks, 2 bishops, 2 knights and 8 pawns.",
     "Шахматы играют на доске 8 на 8 клеток. Первыми ходят белые, потом игроки ходят по очереди. Цель игры - поставить мат: атаковать короля так, чтобы ему некуда было уйти. У каждого 16 фигур: король, ферзь, 2 ладьи, 2 слона, 2 коня и 8 пешек." } },
 { "7k/8/8/8/3R4/8/8/K7 w - - 0 1", "d4", "", "d4d7 h8g8 d7a7", 0,
   { "THE ROOK", "ЛАДЬЯ" },
   { "The rook moves any number of squares in a straight line: forward, back, left or right. It cannot jump over pieces. It captures by moving onto an enemy piece. The rook is strong on open files and ranks. Press A to see a demo.",
     "Ладья ходит на любое число клеток по прямой: вперед, назад, влево или вправо. Через фигуры она не прыгает. Чтобы побить фигуру, ладья встает на ее клетку. Ладья сильна на открытых линиях. Нажмите A для показа." } },
 { "8/7k/8/8/3B4/8/8/K7 w - - 0 1", "d4", "", "d4g7", 0,
   { "THE BISHOP", "СЛОН" },
   { "The bishop moves any number of squares diagonally. It cannot jump over pieces. A bishop always stays on the same colour of squares, so one bishop is light-squared and the other is dark-squared.",
     "Слон ходит на любое число клеток по диагонали. Через фигуры он не прыгает. Слон всегда остается на клетках одного цвета, поэтому один слон светлопольный, а другой - темнопольный." } },
 { "8/8/7k/8/3Q4/8/8/K7 w - - 0 1", "d4", "", "d4d8", 0,
   { "THE QUEEN", "ФЕРЗЬ" },
   { "The queen is the strongest piece. She moves like a rook and a bishop together: any number of squares straight or diagonally. Do not bring her out too early, or the opponent will chase her with minor pieces.",
     "Ферзь - самая сильная фигура. Он ходит как ладья и слон вместе: на любое число клеток по прямой и по диагонали. Не выводите ферзя слишком рано, иначе соперник будет гонять его легкими фигурами." } },
 { "8/7k/8/8/3K4/8/8/8 w - - 0 1", "d4", "", "d4e5", 0,
   { "THE KING", "КОРОЛЬ" },
   { "The king moves one square in any direction. He may never move onto a square attacked by an enemy piece. If the king is attacked, it is check, and you must get out of it at once. Losing the king means losing the game.",
     "Король ходит на одну клетку в любую сторону. Нельзя ставить короля на клетку, которую бьет фигура соперника. Если королю угрожают, это шах, и из-под него нужно сразу выйти. Потеря короля - это проигрыш." } },
 { "7k/8/8/8/3N4/8/8/K7 w - - 0 1", "d4", "", "d4f5", 0,
   { "THE KNIGHT", "КОНЬ" },
   { "The knight moves in an L-shape: two squares in one direction and one square sideways. It is the only piece that can jump over other pieces. A knight in the centre attacks up to 8 squares, in the corner only 2.",
     "Конь ходит буквой Г: две клетки в одну сторону и одна в бок. Это единственная фигура, которая перепрыгивает через другие. Конь в центре бьет до 8 клеток, а в углу только 2." } },
 { "7k/8/8/8/8/8/4P3/K7 w - - 0 1", "e2", "", "e2e4 h8g8 e4e5", 0,
   { "THE PAWN: MOVES", "ПЕШКА: ХОДЫ" },
   { "A pawn moves straight forward one square. From its starting square it may move two squares. A pawn never moves backwards and cannot capture straight ahead. Pawns are the soul of chess: they build the structure of the position.",
     "Пешка ходит вперед на одну клетку. С начальной клетки можно пойти на две. Назад пешка не ходит и вперед не бьет. Пешки - душа шахмат: из них строится структура позиции." } },
 { "7k/8/8/3p1p2/4P3/8/8/K7 w - - 0 1", "e4", "d5 f5", "e4d5", 0,
   { "THE PAWN: CAPTURES", "ПЕШКА: ВЗЯТИЕ" },
   { "A pawn captures one square diagonally forward. Here the white pawn on e4 can go forward to e5 or capture on d5 or f5. Press A to capture.",
     "Пешка бьет по диагонали вперед на одну клетку. Здесь белая пешка e4 может пойти на e5 или побить на d5 либо f5. Нажмите A, чтобы побить." } },
 { "r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1", "e1", "e1 g1 h1 f1", "e1g1", 0,
   { "CASTLING", "РОКИРОВКА" },
   { "Castling moves the king two squares towards a rook and the rook jumps over to the other side of the king. It is allowed only if neither piece has moved, the squares between are empty, and the king is not in check and does not pass an attacked square.",
     "При рокировке король идет на две клетки к ладье, а ладья перепрыгивает на другую сторону от короля. Можно, если ни король, ни ладья еще не ходили, между ними пусто, король не под шахом и не проходит через битое поле." } },
 { "4k3/3p4/8/4P3/8/8/8/4K3 b - - 0 1", "", "d5 e5 d6", "d7d5 e5d6", 0,
   { "EN PASSANT", "ВЗЯТИЕ НА ПРОХОДЕ" },
   { "If a pawn jumps two squares and lands next to an enemy pawn, that pawn may capture it as if it had moved only one square. This right exists for one move only. Press A twice to see it.",
     "Если пешка прыгнула на две клетки и встала рядом с пешкой соперника, та может побить ее так, будто она сделала лишь один шаг. Такое право есть только на один ход. Нажмите A два раза." } },
 { "8/P6k/8/8/8/8/8/K7 w - - 0 1", "a7", "a8", "a7a8q", 0,
   { "PROMOTION", "ПРЕВРАЩЕНИЕ" },
   { "A pawn that reaches the last rank must become a queen, rook, bishop or knight of the same colour. Almost always you choose the queen. This is why a passed pawn is so dangerous.",
     "Пешка, дошедшая до последней горизонтали, превращается в ферзя, ладью, слона или коня своего цвета. Почти всегда выбирают ферзя. Поэтому проходная пешка так опасна." } },
 { START_FEN, "", "", "", 0,
   { "PIECE VALUES", "ЦЕННОСТЬ ФИГУР" },
   { "Pawn = 1, knight = 3, bishop = 3, rook = 5, queen = 9. The king has no price: he cannot be traded. Before a capture count the exchange: giving a rook (5) for a knight (3) loses material. Two bishops are a strong pair.",
     "Пешка = 1, конь = 3, слон = 3, ладья = 5, ферзь = 9. У короля цены нет: его нельзя разменять. Перед взятием считайте обмен: отдать ладью (5) за коня (3) невыгодно. Два слона - сильная пара." } },
 { "6k1/5ppp/8/8/8/8/5PPP/R5K1 w - - 0 1", "a1", "a8 g8", "a1a8", 1,
   { "CHECK AND MATE", "ШАХ И МАТ" },
   { "Check: the king is attacked. You can move the king, block the attack or capture the attacking piece. If none of this is possible, it is checkmate and the game is over. If the side to move has no legal move and is not in check, it is a stalemate: a draw.",
     "Шах: королю угрожают. Можно уйти королем, закрыться или побить атакующую фигуру. Если ничего из этого нельзя, это мат, и игра окончена. Если у стороны нет ходов, а шаха нет - это пат, ничья." } },
};

/* ---------------------------------------------------------------- 2. opening tactics */
static const Page les1[] = {
 { START_FEN, "", "e4 d4 e5 d5", "e2e4 e7e5 d2d4 e5d4", 0,
   { "FIGHT FOR THE CENTRE", "БОРЬБА ЗА ЦЕНТР" },
   { "Start with a pawn to e4 or d4. Pawns and pieces in the centre control more squares and can quickly go to either side. Press A to see 1.e4 e5 2.d4 and a fight for the central squares.",
     "Начинайте ходом пешки e4 или d4. Пешки и фигуры в центре контролируют больше полей и быстро переходят на любой фланг. Нажмите A: 1.e4 e5 2.d4 и борьба за центральные поля." } },
 { START_FEN, "", "f3 c4 c6 f6", "e2e4 e7e5 g1f3 b8c6 f1c4 g8f6", 0,
   { "DEVELOP THE PIECES", "РАЗВИВАЙТЕ ФИГУРЫ" },
   { "Bring knights and bishops out early, toward the centre. Knights first, then bishops. Do not move the same piece twice without a reason, and do not make many pawn moves. This is the Italian Game.",
     "Выводите коней и слонов рано и в сторону центра. Сначала кони, затем слоны. Не ходите без причины одной фигурой дважды и не делайте много пешечных ходов. Это Итальянская партия." } },
 { START_FEN, "", "g1 f1 g8 f8", "e2e4 e7e5 g1f3 b8c6 f1c4 f8c5 e1g1 g8f6 d2d3 e8g8", 0,
   { "CASTLE EARLY", "РОКИРУЙТЕСЬ РАНО" },
   { "Castle within the first 10 moves. The king hides behind the pawns and the rook joins the game. A king left in the centre becomes a target when the files open.",
     "Рокируйтесь в первые 10 ходов. Король прячется за пешками, а ладья вступает в игру. Король в центре становится мишенью, когда открываются линии." } },
 { START_FEN, "", "f7 h5 c4", "e2e4 e7e5 d1h5 b8c6 f1c4 g8f6 h5f7", 1,
   { "EARLY QUEEN RAIDS", "РАННИЙ ВЫХОД ФЕРЗЯ" },
   { "An early queen attack on f7 is the Scholar's mate. Here Black blundered with Nf6 and Qxf7 is mate. The right defence is 3...g6 hitting the queen, or 3...Qe7. And do not repeat it yourself: the queen alone gets chased away.",
     "Ранняя атака ферзя на f7 - детский мат. Здесь черные зевнули ходом Kf6, и Ферзь f7 - мат. Верная защита 3...g6 с ударом по ферзю или 3...Фe7. Сами так тоже не играйте: ферзь один будут гонять." } },
 { START_FEN, "", "", "e2e4 e7e5 g1f3 b8c6 f1c4 g8f6 d2d3 f8c5 c1e3 d7d6 e1g1 e8g8 b1c3 c8e6 d1d2", 0,
   { "FINISH DEVELOPMENT", "ЗАКОНЧИТЕ РАЗВИТИЕ" },
   { "Bring out all minor pieces, castle, then connect the rooks and put them on open files. Only after that start an attack. Look how both sides put every piece to a useful square.",
     "Выведите все легкие фигуры, сделайте рокировку, соедините ладьи и поставьте их на открытые линии. Только потом начинайте атаку. Смотрите, как обе стороны ставят каждую фигуру на полезное поле." } },
 { START_FEN, "", "", "", 0,
   { "OPENING CHECKLIST", "ПАМЯТКА ДЕБЮТА" },
   { "1. Take the centre. 2. Develop knights and bishops. 3. Castle. 4. Connect the rooks. 5. Before each move ask what the opponent threatens. 6. Do not grab pawns at the price of development.",
     "1. Займите центр. 2. Развивайте коней и слонов. 3. Рокируйтесь. 4. Соедините ладьи. 5. Перед каждым ходом спросите, чем грозит соперник. 6. Не хватайте пешки ценой развития." } },
};

/* ---------------------------------------------------------------- 3. middlegame tactics */
static const Page les2[] = {
 { MIDDLE_FEN, "", "e1 e8", "f1e1", 0,
   { "PLAN: OPEN FILES", "ПЛАН: ОТКРЫТЫЕ ЛИНИИ" },
   { "In the middlegame make a plan. Put rooks on open files, bring the worst piece into play, and aim at the weak points of the enemy camp. A move without a purpose is a lost move.",
     "В миттельшпиле нужен план. Ставьте ладьи на открытые линии, подключайте худшую фигуру и цельтесь в слабые места лагеря соперника. Ход без цели - потерянный ход." } },
 { "r3k3/8/8/3N4/8/8/8/4K3 w - - 0 1", "", "c7 e8 a8", "d5c7 e8d8 c7a8", 0,
   { "THE FORK", "ВИЛКА" },
   { "A fork is one piece attacking two or more enemy pieces at once. Knights are best at it. Here Nc7 gives check and attacks the rook, so White wins the rook next move.",
     "Вилка - это когда одна фигура нападает сразу на две и более фигур. Лучше всех вилки ставят кони. Здесь Kc7 дает шах и нападает на ладью, поэтому белые выигрывают ладью." } },
 { "4k3/8/2n5/1B6/8/8/8/4K3 b - - 0 1", "c6", "b5 c6 e8", "", 0,
   { "THE PIN", "СВЯЗКА" },
   { "A pinned piece cannot move because the piece behind it is more valuable, here the king. The knight on c6 has no legal moves. Attack pinned pieces with pawns and more pieces.",
     "Связанная фигура не может ходить, потому что за ней стоит более ценная, здесь король. У коня c6 нет ходов. Нападайте на связанные фигуры пешками и другими фигурами." } },
 { "1q6/8/8/8/1k6/4K3/8/7R w - - 0 1", "h1", "b1 b4 b8", "h1b1 b4a4 b1b8", 0,
   { "THE SKEWER", "РЕНТГЕН" },
   { "A skewer is a pin in reverse: a valuable piece is attacked first and must move, then the piece behind it is lost. Rb1 checks the king and after it moves the rook takes the queen.",
     "Сквозной удар - это обратная связка: сначала атакуют ценную фигуру, она уходит, и теряется фигура за ней. Ладья b1 дает шах, король уходит, и ладья берет ферзя." } },
 { "4k3/8/3q4/8/4N3/8/8/4R1K1 w - - 0 1", "", "e4 d6 e1 e8", "e4d6 e8d8", 0,
   { "DISCOVERED ATTACK", "ВСКРЫТОЕ НАПАДЕНИЕ" },
   { "When a piece moves away it opens the line of another piece. If the moving piece also makes a threat, it is a double blow. Here the knight takes the queen and the rook gives check at once.",
     "Когда фигура уходит, она открывает линию другой фигуры. Если уходящая фигура еще и угрожает, получается двойной удар. Здесь конь берет ферзя, а ладья одновременно дает шах." } },
 { "4k3/8/2n5/1B2p3/8/5N2/8/4K3 w - - 0 1", "", "b5 c6 e5", "b5c6 e8e7 f3e5", 0,
   { "REMOVE THE DEFENDER", "УНИЧТОЖЬТЕ ЗАЩИТНИКА" },
   { "The pawn on e5 is defended by the knight on c6. Take the defender with check, and the pawn falls. Always count attackers and defenders of the target.",
     "Пешка e5 защищена конем c6. Побейте защитника с шахом, и пешка падает. Всегда считайте нападающих и защитников цели." } },
 { MIDDLE_FEN, "", "", "", 0,
   { "TRADES AND MATERIAL", "РАЗМЕНЫ И МАТЕРИАЛ" },
   { "When you are ahead in material, trade pieces: every trade makes the advantage bigger. When you are behind, avoid trades and look for tactics. Never leave a piece without protection: hanging pieces are the main cause of lost games.",
     "Когда вы впереди по материалу, меняйте фигуры: каждый размен усиливает преимущество. Когда позади - избегайте обменов и ищите тактику. Не оставляйте фигуры без защиты: незащищенные фигуры - главная причина поражений." } },
};

/* ---------------------------------------------------------------- 4. endgame tactics */
static const Page les3[] = {
 { "8/5k2/8/8/4P3/8/4K3/8 w - - 0 1", "", "", "e2d3 f7e6 d3c4 e6d6", 0,
   { "ACTIVATE THE KING", "АКТИВНЫЙ КОРОЛЬ" },
   { "In the endgame there is no danger of mate, so the king becomes a strong fighting piece. Bring him to the centre and use him to escort your pawn forward.",
     "В эндшпиле нет опасности мата, поэтому король становится сильной боевой фигурой. Ведите его в центр и используйте, чтобы сопровождать пешку вперед." } },
 { "4k3/8/4K3/4P3/8/8/8/8 w - - 0 1", "", "d6 e6 e8", "e6d6 e8d8 e5e6 d8e8 e6e7 e8f7 d6d7 f7g7 e7e8q", 0,
   { "KING AND PAWN", "КОРОЛЬ И ПЕШКА" },
   { "The king must stand in front of his pawn. Then he leads it to the queening square, using the opposition: the kings face each other and the side that must move gives way. Press A repeatedly to see the win.",
     "Король должен стоять впереди своей пешки. Тогда он проводит ее в ферзи, используя оппозицию: короли стоят друг напротив друга, и уступает тот, кому надо ходить. Нажимайте A, чтобы увидеть выигрыш." } },
 { "8/8/1k6/8/6P1/8/8/4K3 w - - 0 1", "", "g4 g8 c8 c4", "g4g5 b6c5 g5g6 c5d6 g6g7 d6e7 g7g8q", 0,
   { "THE RULE OF THE SQUARE", "ПРАВИЛО КВАДРАТА" },
   { "To know if the king catches a passed pawn, draw a square from the pawn to the last rank. If the king is inside the square when it is his move, he catches the pawn. Here the king is outside, so the pawn queens.",
     "Чтобы понять, догонит ли король проходную пешку, постройте квадрат от пешки до последней горизонтали. Если король в квадрате и его ход, он догонит пешку. Здесь король вне квадрата, поэтому пешка проходит в ферзи." } },
 { "6k1/8/8/8/4P3/8/8/R3K3 w - - 0 1", "a1", "a7 g7", "a1a7 g8f8 e4e5", 0,
   { "ROOK ENDINGS", "ЛАДЕЙНЫЕ ЭНДШПИЛИ" },
   { "Rooks belong behind passed pawns and on the 7th rank, where they attack pawns and cut off the enemy king. Keep your rook active. A passive rook is often worse than a pawn.",
     "Ладьи должны стоять за проходными пешками и на седьмой горизонтали: оттуда они бьют пешки и отрезают короля. Держите ладью активной. Пассивная ладья часто хуже пешки." } },
 { "7k/5Q2/6K1/8/8/8/8/8 b - - 0 1", "h8", "h8", "", 0,
   { "BEWARE OF STALEMATE", "ОСТОРОЖНО, ПАТ" },
   { "When you are winning, do not leave the enemy king without moves if he is not in check. Here Black to move has no legal move and no check: it is a stalemate and the game is drawn. If you are losing, look for it.",
     "Когда вы выигрываете, не оставляйте королю соперника без ходов, если нет шаха. Здесь у черных нет ходов и нет шаха: это пат, ничья. Если вы проигрываете, ищите такую возможность." } },
 { "7k/8/8/8/8/8/PPP5/K7 w - - 0 1", "", "a2 b2 c2", "", 0,
   { "ENDGAME PRINCIPLES", "ПРИНЦИПЫ ЭНДШПИЛЯ" },
   { "Create a passed pawn: a pawn with no enemy pawns in front or on neighbour files. Use your pawn majority for this. Trade pieces, not pawns, when you are ahead. The king and a pawn are worth more than they seem.",
     "Создавайте проходную пешку: у нее нет пешек соперника впереди и на соседних линиях. Используйте для этого пешечное большинство. Когда вы впереди, меняйте фигуры, а не пешки. Король и пешка стоят больше, чем кажется." } },
};

/* ---------------------------------------------------------------- 5. checkmate patterns */
static const Page les4[] = {
 { "7k/8/5K2/8/8/8/8/6Q1 w - - 0 1", "g1", "g7 f6 h8", "g1g7", 1,
   { "KING AND QUEEN", "КОРОЛЬ И ФЕРЗЬ" },
   { "Push the enemy king to the edge with the queen a knight's move away, bring your king close, then mate next to him. Careful about stalemate. Here the king protects the queen and Qg7 is mate.",
     "Загоните короля на край ферзем на ход коня от него, подведите свой король и поставьте мат рядом. Следите за патом. Здесь король защищает ферзя, и Ферзь g7 - мат." } },
 { "7k/8/6K1/8/8/8/8/R7 w - - 0 1", "a1", "a8 g6", "a1a8", 1,
   { "KING AND ROOK", "КОРОЛЬ И ЛАДЬЯ" },
   { "Drive the king to the edge: the rook cuts off ranks, your king takes the opposition, and the rook gives a check on the edge rank. Here Ra8 is mate: the king on g6 covers g7 and h7.",
     "Загоните короля к краю: ладья отрезает горизонтали, ваш король берет оппозицию, и ладья дает шах на крайней горизонтали. Здесь Ладья a8 - мат: король g6 держит g7 и h7." } },
 { "7k/R7/1R6/8/8/8/8/K7 w - - 0 1", "b6", "b8 a7", "b6b8", 1,
   { "TWO ROOKS: THE LADDER", "ДВЕ ЛАДЬИ: ЛЕСЕНКА" },
   { "Two rooks mate without the king's help. One rook cuts off a rank, the other checks on the next rank, then they swap. Each check pushes the king one rank closer to the edge. Here Rb8 is mate.",
     "Две ладьи ставят мат без помощи короля. Одна ладья отрезает горизонталь, другая дает шах на следующей, затем они меняются. Каждый шах оттесняет короля к краю. Здесь Ладья b8 - мат." } },
 { "6k1/5ppp/8/8/8/8/5PPP/R5K1 w - - 0 1", "a1", "a8 g8", "a1a8", 1,
   { "BACK RANK MATE", "МАТ ПО ПОСЛЕДНЕЙ" },
   { "The king is blocked by his own pawns and a rook or queen checks on the last rank. Before each move make a luft: push one pawn in front of the king. Look for this mate against the opponent.",
     "Король закрыт собственными пешками, и ладья или ферзь дает шах по последней горизонтали. Заранее сделайте форточку: сдвиньте одну пешку перед королем. Ищите такой мат и у соперника." } },
 { "6rk/6pp/8/6N1/8/8/8/6K1 w - - 0 1", "g5", "f7 h8", "g5f7", 1,
   { "SMOTHERED MATE", "ЗАДУШЕННЫЙ МАТ" },
   { "A knight gives check to a king surrounded by his own pieces. A knight cannot be blocked, so the king has nowhere to go. Here Nf7 is mate.",
     "Конь дает шах королю, окруженному своими фигурами. Шах коня закрыть нельзя, а королю некуда идти. Здесь Конь f7 - мат." } },
 { "7k/8/6K1/8/8/8/B7/2B5 w - - 0 1", "c1", "b2 a2 g8 h8", "c1b2", 1,
   { "TWO BISHOPS", "ДВА СЛОНА" },
   { "Two bishops of different colours mate together with the king. They cover neighbouring diagonals and push the king into a corner. Here one bishop covers g8, the other checks on b2, and the king on g6 takes away g7 and h7.",
     "Два разнопольных слона ставят мат вместе с королем. Они держат соседние диагонали и загоняют короля в угол. Здесь один слон держит g8, другой дает шах с b2, а король g6 закрывает g7 и h7." } },
 { "7k/8/6KN/8/8/8/8/2B5 w - - 0 1", "c1", "b2 h6 g8 h8", "c1b2", 1,
   { "BISHOP AND KNIGHT", "СЛОН И КОНЬ" },
   { "Bishop and knight can mate too, but it is the hardest mate: the king must be driven to a corner of the bishop's colour. Here the knight takes g8, the king takes g7 and h7, and Bb2 is mate.",
     "Слон и конь тоже могут поставить мат, но это самый трудный мат: короля нужно загнать в угол цвета слона. Здесь конь берет g8, король закрывает g7 и h7, а Слон b2 - мат." } },
 { "8/8/8/8/8/5k2/8/4K1NN w - - 0 1", "", "", "", 0,
   { "TWO KNIGHTS ARE NOT ENOUGH", "ДВА КОНЯ НЕ МАТУЮТ" },
   { "Two knights cannot force a mate against a king that plays correctly. The mate only appears if the defender blunders. So do not trade your last pawn or rook for nothing. Practise the other mates, they are what you need.",
     "Два коня не могут форсированно поставить мат правильно играющему королю. Мат возникает, только если защита ошибется. Не разменивайте последнюю пешку или ладью зря. Тренируйте другие маты, они нужнее." } },
};

/* ---------------------------------------------------------------- 6. defence */
static const Page les5[] = {
 { "r1bqkbnr/pppp1ppp/2n5/4p2Q/2B1P3/8/PPPP1PPP/RNB1K1NR b KQkq - 3 3", "", "f7 h5 c4", "g7g6 h5f3 g8f6", 0,
   { "ASK: WHAT IS THREATENED", "ЧТО МНЕ УГРОЖАЕТ" },
   { "Before every move look at the last move of the opponent and ask what he threatens. Here White threatens Qxf7 mate. Black answers g6, attacking the queen, and the danger is gone.",
     "Перед каждым ходом посмотрите на последний ход соперника и спросите, чем он грозит. Здесь белые грозят Ферзь f7 - мат. Черные отвечают g6 с ударом по ферзю, и опасность исчезла." } },
 { "4k3/8/8/3p4/4P3/8/8/4K3 b - - 0 1", "d5", "d5 e4", "d5e4", 0,
   { "FIVE WAYS TO DEFEND", "ПЯТЬ СПОСОБОВ ЗАЩИТЫ" },
   { "Against an attack you can: 1. move the piece away, 2. protect it, 3. block the line, 4. capture the attacker, 5. counter-attack something bigger. Always check the attacker first: capturing is often best.",
     "От нападения можно: 1. отвести фигуру, 2. защитить ее, 3. закрыть линию, 4. побить нападающего, 5. контратаковать что-то более ценное. Сначала проверьте, нельзя ли побить нападающего." } },
 { "6k1/5ppp/8/8/8/8/5PPP/R5K1 b - - 0 1", "h7", "g8 h7 h6", "h7h6 a1a8 g8h7", 0,
   { "MAKE LUFT", "СДЕЛАЙТЕ ФОРТОЧКУ" },
   { "A pawn move in front of the king gives him an escape square. After h6 the back rank check Ra8 is no longer mate: the king goes to h7. Do it when the position is calm.",
     "Ход пешкой перед королем дает ему поле для отхода. После h6 шах Ладья a8 уже не мат: король уходит на h7. Делайте это, пока позиция спокойна." } },
 { "r1bqkb1r/pppp1ppp/2n2n2/4p3/2B1P3/5N2/PPPP1PPP/RNBQK2R w KQkq - 4 4", "", "e4 f3 c6 f6", "d2d3 f8c5", 0,
   { "KEEP PIECES PROTECTED", "ЗАЩИЩАЙТЕ ФИГУРЫ" },
   { "Pieces that protect each other cannot be won by a single attack. Pawns protecting pieces are the best defenders. Here every piece of both sides stands under protection.",
     "Фигуры, которые защищают друг друга, нельзя выиграть одним ударом. Пешки, прикрывающие фигуры, - лучшие защитники. Здесь все фигуры обеих сторон находятся под защитой." } },
 { MIDDLE_FEN, "", "", "", 0,
   { "TRADE THE ATTACKER", "РАЗМЕНЯЙТЕ АТАКУЮЩУЮ" },
   { "If the opponent attacks your king, trade his most dangerous piece, the queen or the knight near your king. Fewer attackers means less danger. Keep the pawns in front of the king where they are.",
     "Если соперник атакует вашего короля, разменяйте его самую опасную фигуру, ферзя или коня возле вашего короля. Меньше атакующих - меньше опасность. Не двигайте пешки перед королем без нужды." } },
 { MIDDLE_FEN, "", "", "", 0,
   { "NEVER GIVE UP", "НЕ СДАВАЙТЕСЬ" },
   { "When you are losing, set problems: attack, make threats, look for a perpetual check or a stalemate. Many games are saved by a trick in the last moment. When you are winning, stay careful until the mate.",
     "Когда вы проигрываете, создавайте задачи: атакуйте, угрожайте, ищите вечный шах или пат. Многие партии спасают в последний момент. Когда выигрываете, оставайтесь внимательны до самого мата." } },
};

typedef struct { int n; const Page *p; } Lesson;
#define NP(a) ((int)(sizeof(a) / sizeof((a)[0])))
static const Lesson lessons[6] = {
    { NP(les0), les0 }, { NP(les1), les1 }, { NP(les2), les2 },
    { NP(les3), les3 }, { NP(les4), les4 }, { NP(les5), les5 }
};

#endif
