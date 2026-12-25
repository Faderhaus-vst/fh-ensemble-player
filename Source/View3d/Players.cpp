#include "Players.h"

using namespace juce;

namespace ens::v3
{
    namespace
    {
        constexpr uint32_t skins[] = { 0xe8b796, 0xc98d64, 0x8d5a3b, 0xf0c8a8, 0x6d432c, 0xd9a47c };
        constexpr uint32_t hairs[] = { 0x1f140e, 0x110e0d, 0x43291a, 0x8a6334, 0x2b1a11, 0x77736e, 0x4e2013 };
        constexpr uint32_t foreignCloth = 0x2f66ad;      // Musiker eines anderen Players tragen Blau
        constexpr uint32_t dresses[] = { 0x20202a, 0x2a1720, 0x17262a };
        constexpr uint32_t coat = 0x1b1b20, trousers = 0x24232a, shirt = 0xe9e4da, varnish = 0x7d3410, darkVarnish = 0x571f0b, ebony = 0x17120f,
                           brass = 0xe3b04b, silver = 0xcfd3d8, bow = 0xefe6d2, shoe = 0x0c0b0c, robe = 0x2b1a2c;

        /** Farbwerte vorgerechnet: jede Figur braucht nur wenige verschiedene. */
        V3 colourOf (uint32_t rgb)
        {
            struct Entry { uint32_t key = 0xffffffff; V3 value; };
            static thread_local Entry cache[64];
            auto& e = cache[(rgb * 2654435761u) >> 26];
            if (e.key != rgb)
                e = { rgb, linear (rgb) };
            return e.value;
        }

        /** Zeichenstift: Quader, Glieder und runde Teile relativ zu einer Figur. */
        struct Pen
        {
            std::vector<Part>& out;
            M34 base;

            void put (const M34& local, uint32_t rgb, Shape s, Finish f)     { out.push_back ({ base * local, colourOf (rgb), s, f }); }

            void box (float x, float y, float z, float w, float h, float d, uint32_t rgb, float rx = 0, float ry = 0, float rz = 0,
                      Shape s = Shape::box, Finish f = Finish::cloth)
            {
                M34 m;
                if (rx != 0.0f || ry != 0.0f || rz != 0.0f)
                    m = M34::euler (rx, ry, rz);
                m.a = m.a * w;
                m.b = m.b * h;
                m.c = m.c * d;
                m.t = { x, y, z };
                put (m, rgb, s, f);
            }

            /** Quader von p nach q. */
            void limb (V3 p, V3 q, float w, float d, uint32_t rgb, Finish f = Finish::cloth, Shape s = Shape::box, float longer = 0.0f)
            {
                V3 y = q - p;
                const float l = std::max (1.0e-4f, length (y));
                y = y * (1.0f / l);
                const V3 hint = std::abs (y.y) > 0.92f ? V3 { 0, 0, 1 } : V3 { 0, 1, 0 };
                const V3 z = unit (cross (hint, y)), x = unit (cross (y, z));
                M34 m;
                m.a = z * w;
                m.b = y * (l + longer);
                m.c = x * -d;
                m.t = (p + q) * 0.5f;
                put (m, rgb, s, f);
            }
        };

        struct Pose
        {
            V3 leftHand, leftElbow, rightHand, rightElbow;
            float spread = 0.11f, lean = 0.0f, tilt = 0.0f, nod = 0.0f;
        };

        void body (Pen& p, const Musician& m, const Pose& h, bool seated)
        {
            const float y = seated ? 0.0f : 0.40f;
            if (seated)
            {
                p.box (0, .46f, -.02f, .46f, .05f, .44f, 0x2d2a2c);
                p.box (0, .80f, -.25f, .44f, .36f, .04f, 0x2d2a2c);
                for (float s : { -.2f, .2f })
                {
                    p.box (s, .22f, .17f, .03f, .44f, .03f, 0x8b8b90);
                    p.box (s, .40f, -.23f, .03f, .80f, .03f, 0x8b8b90);
                }
                for (float s : { -1.0f, 1.0f })
                {
                    p.limb ({ s * .11f, .56f, -.02f }, { s * h.spread, .56f, .44f }, .16f, .15f, trousers);
                    p.limb ({ s * h.spread, .58f, .42f }, { s * h.spread, .08f, .46f }, .14f, .14f, trousers);
                    p.box (s * h.spread, .04f, .52f, .13f, .08f, .27f, shoe);
                }
            }
            else
                for (float s : { -1.0f, 1.0f })
                {
                    p.box (s * .11f, .52f, 0, .18f, .96f, .19f, trousers);
                    p.box (s * .11f, .04f, .05f, .15f, .08f, .30f, shoe);
                }

            const float tz = h.lean * .5f;
            const uint32_t cloth = m.dress != 0 ? m.dress : coat;
            p.box (0, .84f + y, tz * .5f, .44f, .56f, .25f, cloth, h.lean);
            if (m.dress == 0)
            {
                p.box (0, .93f + y, .127f + tz * .75f, .13f, .36f, .012f, shirt, h.lean);
                p.box (0, 1.075f + y, .14f + tz, .11f, .045f, .02f, shoe, h.lean);
            }
            p.box (0, 1.15f + y, .01f + tz, .12f, .08f, .12f, m.skin);
            const float hy = 1.32f + y, hz = .03f + tz;
            p.box (0, hy, hz, .27f, .27f, .26f, m.skin, h.nod, 0, h.tilt);
            p.box (0, hy + .125f, hz - .015f, .30f, .09f, .30f, m.hair, h.nod, 0, h.tilt);
            p.box (0, hy + .01f, hz - .125f, .295f, m.longHair ? .36f : .22f, .07f, m.hair, h.nod, 0, h.tilt);
            for (float s : { -.065f, .065f })
                p.box (s, hy + .01f, hz + .133f, .036f, .044f, .01f, 0x16110f, h.nod);

            const auto arm = [&] (float s, V3 e, V3 a)
            {
                e.y += y;
                a.y += y;
                p.limb ({ s * .27f, 1.05f + y, tz }, e, .125f, .125f, cloth, Finish::cloth, Shape::box, .05f);
                p.limb (e, a, .10f, .10f, cloth, Finish::cloth, Shape::box, .02f);
                p.box (a.x, a.y, a.z, .10f, .10f, .10f, m.skin);
            };
            arm (1.0f, h.leftElbow, h.leftHand);
            arm (-1.0f, h.rightElbow, h.rightHand);
        }

        void stand (Pen& p, float z, float y = 0.0f)
        {
            y -= .10f;
            p.box (0, .48f + y * .5f, z, .025f, .96f + y, .025f, 0x1a1a1c);
            p.box (0, .02f, z, .34f, .025f, .05f, 0x1a1a1c);
            p.box (0, .02f, z, .05f, .025f, .34f, 0x1a1a1c);
            p.box (0, 1.0f + y, z, .52f, .34f, .02f, 0x1f1f22, .55f);
            p.box (0, 1.01f + y, z - .015f, .42f, .28f, .012f, 0xf4eedd, .55f);
        }

        /** Streichinstrument aus Quadern: a = unten, b = Schnecke. */
        void fiddle (Pen& p, V3 a, V3 b, float s, uint32_t rgb)
        {
            const float neck = std::pow (s, .55f);
            const auto part = [&] (float from, float to, float w, float d, uint32_t c, float k)
            {
                p.limb (mix (a, b, from), mix (a, b, to), w * k, d * k, c, Finish::gloss);
            };
            part (0, .22f, .21f, .055f, rgb, s);
            part (.20f, .36f, .135f, .055f, rgb, s);
            part (.34f, .54f, .175f, .055f, rgb, s);
            part (.30f, .96f, .035f, .075f, ebony, neck);
            part (.95f, 1.03f, .05f, .06f, darkVarnish, neck);
            part (.10f, .30f, .03f, .072f, ebony, s);
        }

        Pose pose (V3 l, V3 el, V3 r, V3 er)
        {
            Pose h;
            h.leftHand = l;
            h.leftElbow = el;
            h.rightHand = r;
            h.rightElbow = er;
            return h;
        }
    }

    float swingSpeed (Player k)
    {
        return k == Player::timpani || k == Player::bassDrum ? 9.0f : k == Player::choir ? 3.0f : 4.2f;
    }

    void buildMusician (const Musician& m, float s, float time, std::vector<Part>& out)
    {
        Pen p { out, {} };
        p.base = M34::euler (0, m.turn, 0);
        p.base.a = p.base.a * m.height;
        p.base.b = p.base.b * m.height;
        p.base.c = p.base.c * m.height;
        p.base.t = m.pos;

        switch (m.kind)
        {
            case Player::violin:
            case Player::viola:
            {
                const bool big = m.kind == Player::viola;
                const float hx = -.20f - s * .13f, hz = .40f + s * .07f;
                auto h = pose ({ .36f, 1.03f, .50f }, { .38f, .80f, .24f }, { hx, 1.04f + s * .02f, hz }, { -.44f, .90f, .16f });
                h.tilt = -.16f;
                h.nod = .1f;
                body (p, m, h, true);
                fiddle (p, { .10f, 1.13f, .14f }, { .40f, 1.10f, .60f }, big ? 1.12f : 1.0f, big ? darkVarnish : varnish);
                p.limb ({ hx, 1.07f + s * .02f, hz }, { hx + .62f, 1.21f, hz - .13f }, .016f, .022f, bow);
                stand (p, 1.02f);
                break;
            }
            case Player::cello:
            {
                const float hx = -.30f - s * .14f;
                auto h = pose ({ .15f, 1.12f, .32f }, { .42f, .90f, .14f }, { hx, .66f, .52f }, { -.46f, .80f, .22f });
                h.spread = .30f;
                h.lean = .05f;
                body (p, m, h, true);
                fiddle (p, { 0, .30f, .56f }, { .05f, 1.42f, .16f }, 2.35f, varnish);
                p.limb ({ 0, .30f, .56f }, { -.01f, .01f, .66f }, .02f, .02f, silver);
                p.limb ({ hx, .66f, .54f }, { hx + .74f, .73f, .66f }, .018f, .024f, bow);
                stand (p, 1.25f);
                break;
            }
            case Player::bass:
            {
                const float hx = -.30f - s * .14f;
                auto h = pose ({ .24f, 1.10f, .34f }, { .46f, .86f, .14f }, { hx, .50f, .50f }, { -.46f, .72f, .18f });
                h.lean = .08f;
                body (p, m, h, false);
                fiddle (p, { .10f, .20f, .52f }, { .18f, 2.02f, .24f }, 3.3f, darkVarnish);
                p.limb ({ .10f, .20f, .52f }, { .10f, .01f, .55f }, .025f, .025f, silver);
                p.limb ({ hx, .90f, .54f }, { hx + .74f, .96f, .74f }, .02f, .028f, bow);
                stand (p, 1.35f, .25f);
                break;
            }
            case Player::flute:
            {
                auto h = pose ({ -.18f, 1.22f, .24f }, { .20f, .92f, .30f }, { -.42f, 1.18f, .20f }, { -.46f, .86f, .12f });
                h.tilt = .08f;
                h.nod = s * .05f;
                body (p, m, h, true);
                p.limb ({ .12f, 1.255f, .19f }, { -.62f, 1.21f, .20f }, .028f, .028f, silver, Finish::metal);
                stand (p, 1.0f);
                break;
            }
            case Player::oboe:
            case Player::clarinet:
            {
                auto h = pose ({ .04f, .98f, .38f }, { .32f, .80f, .22f }, { -.04f, .84f, .44f }, { -.34f, .74f, .24f });
                h.nod = .08f + s * .05f;
                body (p, m, h, true);
                p.limb ({ 0, 1.24f, .18f }, { 0, .70f, .52f }, .038f, .038f, ebony, Finish::gloss);
                p.limb ({ 0, .76f, .48f }, { 0, .66f, .545f }, .075f, .075f, ebony, Finish::gloss);
                p.limb ({ 0, 1.10f, .27f }, { 0, .92f, .385f }, .044f, .044f, silver, Finish::metal);
                stand (p, 1.05f);
                break;
            }
            case Player::bassoon:
            {
                auto h = pose ({ .10f, 1.02f, .30f }, { .36f, .82f, .20f }, { -.14f, .72f, .30f }, { -.38f, .74f, .10f });
                h.nod = s * .05f;
                body (p, m, h, true);
                p.limb ({ -.26f, .34f, .16f }, { .20f, 1.72f, .24f }, .06f, .06f, 0x5b1f10, Finish::gloss);
                p.limb ({ .20f, 1.66f, .24f }, { .21f, 1.76f, .242f }, .075f, .075f, bow);
                p.limb ({ .04f, 1.24f, .20f }, { .10f, 1.36f, .24f }, .012f, .012f, silver, Finish::metal);
                stand (p, 1.05f);
                break;
            }
            case Player::horn:
            {
                auto h = pose ({ .16f, .92f, .34f }, { .36f, .78f, .16f }, { -.24f, .78f, .20f }, { -.44f, .78f, 0 });
                h.nod = s * .04f;
                body (p, m, h, true);
                p.box (-.02f, .90f, .32f, .40f, .40f, .40f, brass, 0, .35f, 0, Shape::ring, Finish::metal);
                p.box (-.02f, .90f, .32f, .26f, .26f, .40f, brass, 0, .35f, 0, Shape::ring, Finish::metal);
                p.box (-.26f, .74f, .20f, .30f, .26f, .30f, brass, 1.5f, 0, 1.1f, Shape::bell, Finish::metal);
                p.limb ({ 0, 1.23f, .17f }, { .06f, 1.06f, .32f }, .02f, .02f, brass, Finish::metal);
                stand (p, 1.1f);
                break;
            }
            case Player::trumpet:
            {
                auto h = pose ({ .05f, 1.16f, .40f }, { .34f, .92f, .28f }, { -.05f, 1.18f, .42f }, { -.34f, .92f, .28f });
                h.nod = s * .04f;
                body (p, m, h, true);
                p.limb ({ 0, 1.235f, .18f }, { 0, 1.215f, .66f }, .025f, .025f, brass, Finish::metal);
                p.limb ({ 0, 1.15f, .30f }, { 0, 1.145f, .56f }, .025f, .025f, brass, Finish::metal);
                for (float z : { .38f, .43f, .48f })
                    p.box (0, 1.19f, z, .03f, .14f, .03f, brass, 0, 0, 0, Shape::box, Finish::metal);
                p.box (0, 1.213f, .72f, .15f, .16f, .15f, brass, 1.57f, 0, 0, Shape::bell, Finish::metal);
                stand (p, 1.2f);
                break;
            }
            case Player::trombone:
            {
                const float z = .62f + s * .16f;
                body (p, m, pose ({ .08f, 1.16f, .30f }, { .36f, .92f, .18f }, { -.04f, 1.06f, z }, { -.34f, .92f, .34f }), true);
                for (float y : { 1.23f, 1.05f })
                    p.limb ({ -.02f, y, .18f }, { -.02f, y - .03f, z + .42f }, .022f, .022f, brass, Finish::metal);
                p.limb ({ -.02f, 1.20f, z + .42f }, { -.02f, 1.02f, z + .42f }, .024f, .024f, brass, Finish::metal);
                p.limb ({ .13f, 1.26f, -.25f }, { .13f, 1.24f, .52f }, .026f, .026f, brass, Finish::metal);
                p.box (.13f, 1.235f, .62f, .22f, .24f, .22f, brass, 1.57f, 0, 0, Shape::bell, Finish::metal);
                stand (p, 1.45f);
                break;
            }
            case Player::tuba:
            {
                auto h = pose ({ .20f, .86f, .34f }, { .40f, .78f, .12f }, { -.16f, .86f, .40f }, { -.42f, .78f, .14f });
                h.nod = s * .03f;
                body (p, m, h, true);
                p.box (.02f, .82f, .32f, .56f, .70f, .75f, brass, 0, .2f, 0, Shape::ring, Finish::metal);
                p.box (.02f, .82f, .32f, .20f, .56f, .20f, brass, 0, 0, 0, Shape::cylinder, Finish::metal);
                p.box (.20f, 1.46f, .26f, .50f, .44f, .50f, brass, 0, 0, 0, Shape::bell, Finish::metal);
                p.limb ({ 0, 1.23f, .18f }, { .02f, 1.05f, .32f }, .025f, .025f, brass, Finish::metal);
                stand (p, 1.2f);
                break;
            }
            case Player::timpani:
            {
                for (int i = 0; i < 4; ++i)
                {
                    const float a = (-66.0f + (float) i * 44.0f) * rad, x = std::sin (a) * .98f, z = std::cos (a) * .80f + .08f;
                    p.box (x, .50f, z, .74f, .52f, .74f, 0xb5652f, 0, 0, 0, Shape::kettle, Finish::gloss);
                    p.box (x, .80f, z, .80f, .05f, .80f, 0xd9d4c8, 0, 0, 0, Shape::cylinder);
                    p.box (x, .765f, z, .83f, .035f, .83f, silver, 0, 0, 0, Shape::cylinder, Finish::metal);
                    p.box (x, .13f, z, .40f, .26f, .40f, 0x3a3a3e, 0, 0, 0, Shape::cylinder);
                }
                const float a = std::max (0.0f, s), b = std::max (0.0f, -s);
                auto h = pose ({ .30f, .72f + a * .28f, .52f }, { .42f, .80f, .18f }, { -.30f, .72f + b * .28f, .52f }, { -.42f, .80f, .18f });
                h.lean = .08f;
                body (p, m, h, false);
                p.limb ({ .30f, 1.12f + a * .28f, .52f }, { .26f, .96f + a * .46f, .86f }, .02f, .02f, 0xd8b27a);
                p.box (.26f, .95f + a * .46f, .88f, .07f, .07f, .07f, shirt);
                p.limb ({ -.30f, 1.12f + b * .28f, .52f }, { -.26f, .96f + b * .46f, .86f }, .02f, .02f, 0xd8b27a);
                p.box (-.26f, .95f + b * .46f, .88f, .07f, .07f, .07f, shirt);
                break;
            }
            case Player::bassDrum:
                p.box (.62f, 1.02f, .32f, 1.02f, .46f, 1.02f, 0x7c2a22, 0, 0, 1.57f, Shape::cylinder);
                p.box (.38f, 1.02f, .32f, .96f, .02f, .96f, 0xe6dfcf, 0, 0, 1.57f, Shape::cylinder);
                p.box (.86f, 1.02f, .32f, .96f, .02f, .96f, 0xe6dfcf, 0, 0, 1.57f, Shape::cylinder);
                p.box (.62f, .24f, .32f, .5f, .48f, .7f, 0x2a2a2e);
                body (p, m, pose ({ .24f, .80f, .34f }, { .40f, .80f, .10f }, { -.10f + s * .10f, .76f, .46f }, { -.42f, .78f, .14f }), false);
                p.limb ({ -.10f + s * .10f, 1.16f, .46f }, { .22f + s * .08f, 1.10f, .40f }, .025f, .025f, 0xd8b27a);
                p.box (.26f + s * .08f, 1.09f, .39f, .13f, .13f, .13f, shirt);
                break;
            case Player::harp:
            {
                constexpr uint32_t g = 0xc8933c;
                auto h = pose ({ .24f, 1.02f, .52f + s * .04f }, { .42f, .84f, .24f }, { -.12f, 1.02f, .50f - s * .04f }, { -.40f, .84f, .22f });
                h.spread = .24f;
                body (p, m, h, true);
                p.limb ({ .06f, .16f, .52f }, { .06f, 1.42f, .20f }, .30f, .17f, 0x8a4a1f, Finish::gloss);
                p.box (.06f, .08f, .82f, .36f, .16f, .80f, g, 0, 0, 0, Shape::box, Finish::gloss);
                p.limb ({ .06f, .10f, 1.16f }, { .06f, 1.80f, 1.16f }, .075f, .075f, g, Finish::metal, Shape::cylinder);
                p.limb ({ .06f, 1.40f, .20f }, { .06f, 1.52f, .56f }, .07f, .12f, g, Finish::gloss);
                p.limb ({ .06f, 1.50f, .54f }, { .06f, 1.42f, .84f }, .07f, .12f, g, Finish::gloss);
                p.limb ({ .06f, 1.40f, .82f }, { .06f, 1.82f, 1.18f }, .07f, .12f, g, Finish::gloss);
                p.box (.06f, 1.84f, 1.16f, .15f, .10f, .15f, g, 0, 0, 0, Shape::box, Finish::gloss);
                for (int i = 0; i < 9; ++i)
                {
                    const float t = (float) i / 9.0f;
                    p.limb ({ .06f, .30f + (1.0f - t) * .96f, .32f + t * .16f + .02f }, { .06f, 1.44f + (i > 6 ? (float) (i - 6) * .08f : 0.0f), .32f + t * .80f }, .007f, .007f, 0xf3ead6);
                }
                break;
            }
            case Player::piano:
            {
                constexpr uint32_t k = 0x0d0d10;
                const auto lacquer = [&] (float x, float y, float z, float w, float h, float d, float rx = 0, float rz = 0) { p.box (x, y, z, w, h, d, k, rx, 0, rz, Shape::box, Finish::gloss); };
                lacquer (0, .82f, 1.15f, 1.46f, .30f, 1.10f);
                lacquer (.20f, .82f, 2.0f, 1.06f, .30f, .72f);
                lacquer (.38f, .82f, 2.50f, .68f, .30f, .40f);
                lacquer (0, .74f, .52f, 1.46f, .10f, .26f);
                p.box (0, .80f, .50f, 1.28f, .03f, .17f, 0xf6f1e6);
                p.box (0, .825f, .54f, 1.24f, .02f, .09f, 0x101012);
                lacquer (-.12f, 1.42f, 1.62f, 1.44f, .035f, 1.70f, 0, -.72f);
                p.box (.25f, .985f, 1.55f, .9f, .01f, 1.2f, 0xb98b3e, 0, 0, 0, Shape::box, Finish::metal);
                lacquer (-.6f, .34f, .8f, .10f, .68f, .10f);
                lacquer (.6f, .34f, .8f, .10f, .68f, .10f);
                lacquer (.38f, .34f, 2.45f, .10f, .68f, .10f);
                p.box (0, 1.10f, .84f, .60f, .26f, .02f, k, -.25f);
                auto h = pose ({ .26f, .86f + s * .03f, .46f }, { .36f, .78f, .16f }, { -.26f, .86f - s * .03f, .46f }, { -.36f, .78f, .16f });
                h.lean = .06f;
                body (p, m, h, true);
                break;
            }
            case Player::choir:
                body (p, m, pose ({ .13f, .78f, .32f }, { .36f, .76f, .12f }, { -.13f, .78f, .32f }, { -.36f, .76f, .12f }), false);
                p.box (-.10f, 1.22f, .36f, .20f, .27f, .02f, 0x6d1522, -.7f, .25f);
                p.box (.10f, 1.22f, .36f, .20f, .27f, .02f, 0x6d1522, -.7f, -.25f);
                p.box (0, 1.655f, .162f, .07f, .02f + std::abs (s) * .05f, .012f, 0x5a1a16);
                break;
            case Player::conductor:
            {
                const float u = std::sin (time), v = std::abs (std::cos (time));
                p.box (0, .10f, 0, 1.25f, .20f, 1.25f, 0x5a3018, 0, 0, 0, Shape::box, Finish::gloss);
                p.box (0, .205f, 0, 1.13f, .012f, 1.13f, 0x6d1522);
                const auto floor = p.base;
                p.base = p.base * M34::move ({ 0, .21f, 0 });
                auto h = pose ({ .46f + u * .06f, 1.02f + v * .10f, .42f }, { .48f, .86f, .14f }, { -.42f - u * .12f, 1.10f + v * .16f, .44f }, { -.50f, .90f, .16f });
                h.nod = .05f;
                body (p, m, h, false);
                p.limb ({ -.42f - u * .12f, 1.50f + v * .16f, .44f }, { -.30f - u * .22f, 1.66f + v * .24f, .80f }, .012f, .012f, 0xfffaf0);
                p.base = floor;
                stand (p, 1.0f, .12f);
                break;
            }
            case Player::count:
                break;
        }
    }

    //==============================================================================
    float metresPerUnit (int layout)
    {
        static const float k[numLayouts] = { 11.0f, 11.0f, 9.0f, 3.5f };
        return k[jlimit (0, numLayouts - 1, layout)];
    }

    V3 stageToWorld (int layout, Point<float> s)
    {
        const float k = metresPerUnit (layout);
        return { podiumAt.x + s.x * k, podiumAt.y, podiumAt.z - s.y * k };
    }

    Point<float> worldToStage (int layout, V3 w)
    {
        const float k = metresPerUnit (layout);
        return { (w.x - podiumAt.x) / k, (podiumAt.z - w.z) / k };
    }

    float floorAt (int layout, bool panorama, float x, float z)
    {
        if (panorama || layout == layoutQuartet)
            return podiumAt.y;
        const float r = std::hypot (x - podiumAt.x, z - podiumAt.z), a = std::abs (std::atan2 (x - podiumAt.x, podiumAt.z - z)) / rad;
        float h = 0.0f;
        for (const auto& q : risers)
            if (r > q[0] && r < riserOuter + 0.3f && a < q[2])
                h = q[1];
        return podiumAt.y + h;
    }

    Player playerFor (int section, const String& slotName, int i)
    {
        const auto n = slotName.toLowerCase().replace (String::charToString ((juce_wchar) 0xf6), "oe");
        const auto has = [&n] (std::initializer_list<const char*> words)
        {
            for (auto* w : words)
                if (n.contains (w))
                    return true;
            return false;
        };
        switch (section)
        {
            case secViola:      return Player::viola;
            case secCello:      return Player::cello;
            case secBass:       return Player::bass;
            case secHorns:      return Player::horn;
            case secChoir:      return Player::choir;
            case secWoodwind:
            {
                Player named[4];
                int count = 0;
                if (has ({ "flute", "piccolo", "floete" }))              named[count++] = Player::flute;
                if (has ({ "oboe", "english horn", "englischhorn" }))   named[count++] = Player::oboe;
                if (has ({ "clarinet", "klarinette" }))                 named[count++] = Player::clarinet;
                if (has ({ "bassoon", "fagott" }))                      named[count++] = Player::bassoon;
                static const Player all[] = { Player::flute, Player::oboe, Player::flute, Player::clarinet, Player::bassoon };
                return count > 0 ? named[i % count] : all[i % 5];
            }
            case secBrass:
            {
                Player named[3];
                int count = 0;
                if (has ({ "trumpet", "trompete" }))    named[count++] = Player::trumpet;
                if (has ({ "trombone", "posaune" }))    named[count++] = Player::trombone;
                if (has ({ "tuba" }))                   named[count++] = Player::tuba;
                static const Player all[] = { Player::trumpet, Player::trumpet, Player::trumpet, Player::trombone, Player::trombone, Player::tuba };
                return count > 0 ? named[i % count] : all[i % 6];
            }
            case secPercussion:
                if (has ({ "timpani", "pauke" }) && ! has ({ "drum", "trommel" }))  return Player::timpani;
                if (has ({ "drum", "trommel", "snare", "cymbal" }) && ! has ({ "timpani", "pauke" })) return Player::bassDrum;
                return i % 2 == 0 ? Player::timpani : Player::bassDrum;
            case secHarpPiano:
                return has ({ "piano", "klavier", "keys", "celesta" }) ? Player::piano : Player::harp;
            default:
                return Player::violin;
        }
    }

    namespace
    {
        struct Seat { float radius, angle; };

        /** Plätze einer Sektion, nach Winkel geordnet (so sitzen geteilte Gruppen nebeneinander). */
        std::vector<Seat> seatsOf (int layout, int section)
        {
            const auto z = zoneOf (layout, section);
            const float k = metresPerUnit (layout), inner = z.inner * k, outer = z.outer * k, middle = 0.5f * (inner + outer);
            const float centre = 0.5f * (z.fromDeg + z.toDeg);

            if (section == secHarpPiano)
                return { { middle, centre } };
            if (section == secPercussion)
            {
                if (layout == layoutAmerican || layout == layoutGerman)
                    return { { middle, centre + 7.0f }, { middle, centre - 9.0f } };
                return { { middle, centre } };
            }
            if (layout == layoutQuartet)
            {
                if (section == secChoir)
                    return { { middle, centre - 11.0f }, { middle, centre }, { middle, centre + 11.0f } };
                return { { middle, centre } };
            }
            if (section == secNone)
                return { { middle, centre - 6.0f }, { middle, centre + 6.0f } };

            float across = 1.35f, behind = 1.42f, halfAngle = 0.5f * (z.toDeg - z.fromDeg);
            switch (section)
            {
                case secCello:      across = 1.55f; break;
                case secBass:       across = 1.62f; behind = 1.6f; break;
                case secBrass:      across = 1.45f; behind = 2.0f; break;
                case secHorns:      across = 1.40f; break;
                case secChoir:      across = 1.28f; behind = 0.95f; halfAngle = std::min (halfAngle, 34.0f); break;
                default: break;
            }
            int rows = 1 + (int) ((outer - inner - 0.6f) / behind);
            if (layout == layoutChamber)
                rows = std::min (rows, 2);
            rows = std::max (1, rows);

            std::vector<Seat> seats;
            for (int r = 0; r < rows; ++r)
            {
                const float radius = middle + ((float) r - 0.5f * (float) (rows - 1)) * behind;
                const int n = std::max (1, roundToInt (2.0f * halfAngle * rad * radius / across));
                for (int i = 0; i < n; ++i)
                    seats.push_back ({ radius, centre + halfAngle * (2.0f * ((float) i + 0.5f) / (float) n - 1.0f) });
            }
            return seats;
        }

        Musician dressed (int slot, Player kind, int seed)
        {
            Rng r (4242 + seed * 7919);
            for (int i = 0; i < 3; ++i)
                r();
            Musician m;
            m.slot = slot;
            m.kind = kind;
            m.skin = skins[(int) (r() * 5.999f)];
            m.hair = hairs[(int) (r() * 6.999f)];
            m.longHair = r() < 0.42f;
            m.dress = kind == Player::choir ? robe : r() < 0.30f ? dresses[(int) (r() * 2.999f)] : 0;
            m.phase = r() * 0.5f;
            m.height = 0.95f + r() * 0.09f;
            return m;
        }
    }

    void seatMusicians (const std::vector<StageSlot>& slots, int layout, bool panorama, std::vector<Musician>& out, std::vector<Group>& groups)
    {
        out.clear();
        groups.assign (slots.size(), {});

        if (panorama)
        {
            for (size_t i = 0; i < slots.size(); ++i)
            {
                const auto& s = slots[i];
                if (! s.shown)
                    continue;
                auto m = dressed ((int) i, playerFor (s.section, s.name, 0), (int) i);
                if (s.foreign)
                    m.dress = foreignCloth;
                m.pos = { s.pan * panoramaHalfWidth, podiumAt.y, 2.6f - (6.0f - jlimit (-30.0f, 6.0f, s.volumeDb)) * 0.36f };
                m.turn = -m.pos.x * 0.02f;
                m.height = 1.12f;
                groups[i] = { m.pos, 1 };
                out.push_back (m);
            }
            return;
        }

        for (int section = secNone; section < numSections; ++section)
        {
            std::vector<int> here;
            for (size_t i = 0; i < slots.size(); ++i)
                if (slots[i].shown && slots[i].section == section)
                    here.push_back ((int) i);
            if (here.empty())
                continue;

            auto seats = seatsOf (layout, section);
            std::stable_sort (seats.begin(), seats.end(), [] (const Seat& a, const Seat& b) { return a.angle < b.angle; });
            const int share = (int) here.size(), count = (int) seats.size();

            for (int j = 0; j < share; ++j)
            {
                const int slot = here[(size_t) j];
                const auto& s = slots[(size_t) slot];
                // jeder Slot bekommt ein Stück der Sektion; gibt es mehr Slots als Plätze, rücken sie zusammen
                int from = j * count / share, to = (j + 1) * count / share;
                const bool squeezed = to <= from;
                if (squeezed)
                {
                    from = std::min (count - 1, from);
                    to = from + 1;
                }
                auto& g = groups[(size_t) slot];
                for (int i = from; i < to && (int) out.size() < maxMusicians; ++i)
                {
                    const auto& seat = seats[(size_t) i];
                    const float a = seat.angle * rad;
                    auto m = dressed (slot, playerFor (section, s.name, i - from), section * 64 + i + (squeezed ? j * 512 : 0));
                    if (s.foreign)
                        m.dress = foreignCloth;
                    const float k = metresPerUnit (layout);
                    m.pos.x = podiumAt.x + std::sin (a) * seat.radius + s.offset.x * k + (squeezed ? 0.45f * (float) (j % 3 - 1) : 0.0f);
                    m.pos.z = podiumAt.z - std::cos (a) * seat.radius - s.offset.y * k + (squeezed ? 0.5f * (float) (j / 3 % 3) : 0.0f);
                    m.pos.y = floorAt (layout, false, m.pos.x, m.pos.z);
                    m.turn = -std::atan2 (m.pos.x - podiumAt.x, podiumAt.z - m.pos.z) + (m.phase - 0.25f) * 0.28f;
                    g.centre += m.pos;
                    g.centre.y = m.pos.y * (float) (g.count + 1);
                    ++g.count;
                    out.push_back (m);
                }
                if (g.count > 0)
                    g.centre = g.centre * (1.0f / (float) g.count);
            }
        }
    }
}
